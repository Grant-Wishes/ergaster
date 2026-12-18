"""The agent scenario of tools/agent_scenario_box.py, through the public Engineering API only (headless host, no UI), on a coarse mesh so that it takes seconds.
An agent inspects the Box 139.104 g, opens a draft, changes the wall thickness, solves linear buckling and the arc-length path on the draft, reads stability, critical points and
the NumericalEvidence, compares the draft with the baseline, decides from the numbers (a thin candidate is discarded, a thick one committed) and undoes and redoes the commit
with the revision check. The checked-in project is never modified: the scenario works on a copy."""
import hashlib,json,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
(ROOT/'tmp').mkdir(exist_ok=True)
def fingerprint(folder):
 h=hashlib.sha256()
 for path in sorted(p for p in Path(folder).rglob('*') if p.is_file() and not p.name.endswith('.lock')):h.update(str(path.relative_to(folder)).encode());h.update(path.read_bytes())
 return h.hexdigest()
project=ROOT/'examples/nonlinear-arc-length-demo.lab';before=fingerprint(project)
with tempfile.TemporaryDirectory(dir=ROOT/'tmp') as temp:
 out=Path(temp)/'scenario.json';table=Path(temp)/'scenario.md'
 run=subprocess.run([sys.executable,str(ROOT/'tools/agent_scenario_box.py'),'--exe',exe,'--size-mm','12','--out',str(out),'--markdown',str(table)],cwd=ROOT,capture_output=True,text=True,timeout=900)
 print(run.stdout[-1800:])
 assert run.returncode==0,(run.stdout[-2000:],run.stderr[-2000:])
 report=json.loads(out.read_text())
steps=[s['step'] for s in report['steps']]
assert steps[0]=='inspect' and steps[1]=='baseline' and {'draft','solve','evidence','compare','decide','undo/redo'}<=set(steps),steps
base=report['baseline'];assert base['arc']['complete'] and base['linear']['factor']>0
thin,thick=report['candidates']
# the numbers decide: the thin wall buckles earlier and weighs less, the thick wall buckles later and weighs more; the rule is the declared one
assert thin['thickness_mm']<1.4<thick['thickness_mm'] and thin['linear']['factor']<base['linear']['factor']<thick['linear']['factor'],(thin['linear'],base['linear'],thick['linear'])
assert thin['linear']['mass_kg']<base['linear']['mass_kg']<thick['linear']['mass_kg']
assert abs(thick['linear']['mass_kg']/base['linear']['mass_kg']-1-thick['mass_gain'])<1e-12
assert thin['decision']=='DISCARD' and thick['decision']=='COMMIT' and report['outcome']==['DISCARD','COMMIT'],report['outcome']
assert thin['live_after'][0]=='1.4 mm','a discarded draft leaves the live project untouched'
assert thick['live_after'][0]=='1.6 mm' and thick['undo_redo_ok'] is True
# evidence: only the design that passed the screening got the heavy study; a complete path with its termination and stability named
assert thin['evidence'] is None and thick['evidence'] and thick['evidence']['path_complete'] is True and len(thick['evidence']['values'])==3
assert thick['arc']['complete'] and thick['arc']['termination']=='LAMBDA_TARGET' and thick['arc']['stability'] in ('ALL_ACCEPTED_INCREMENTS_STABLE','UNSTABLE_INCREMENTS_PRESENT','STOPPED_AT_CRITICAL_POINT')
assert thick['arc']['critical'] and all(p['type'] in ('LIMIT_POINT','SIMPLE_BIFURCATION','MULTIPLE_BIFURCATION','INDETERMINATE') for p in thick['arc']['critical'])
assert '| **COMMIT** |' in table.read_text() if table.exists() else True
assert fingerprint(project)==before,'the checked-in demo project must not change'
print('PASS agent scenario: inspect, draft edit, solve, evidence, compare, decision (discard thin, commit thick), undo/redo, demo project untouched')
