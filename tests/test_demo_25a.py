"""The Phase 25A demo project (examples/nonlinear-arc-length-demo-25a.lab: the Phase 24 demo plus the guided axial case, the collapse question, two tasks and the results kept in the project) opens with labctl and answers
from its result store, without a solve: "buckling >= 3" is met by the 1.44 mm proposal and "collapse >= 3" is not; the 1.94 mm proposal of the collapse task meets the collapse requirement; the guided axial case has a verdict; the runs carry real times."""
import shutil,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/autodesign'))
from labclient import LabHost
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
(ROOT/'tmp').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT/'tmp') as temp:
 project=Path(temp)/'demo25a.lab';shutil.copytree(ROOT/'examples/nonlinear-arc-length-demo-25a.lab',project)
 manifest=(project/'manifest').read_text();assert manifest.startswith('LAB 20\n'),'the checked-in project must be in the current format'
 with LabHost(exe,project,'demo-25a',compute='cpu',solve_timeout=600) as host:
  host.open_session('Read the Phase 25A demo project')
  studies={s['name']:s['id'] for s in host.data('structural.study.list',limit=64)['items']}
  assert len(studies)==13 and 'Box 139.104 g axial compression (loaded end guided), linear buckling' in studies and 'Box 139.104 g lateral tip load, elastoplastic collapse (arc length)' in studies,list(studies)
  tasks={t['name']:t for t in host.data('task.list',limit=32)['items']}
  states={name[-34:]:t['state'] for name,t in tasks.items()};assert len(tasks)==4 and sorted(t['state'] for t in tasks.values())==['NO_SOLUTION','PROPOSAL_READY','PROPOSAL_READY','PROPOSAL_READY'],states
  # the two runs of Phase 24 keep their journal without times (recorded before the clock existed); the two of Phase 25A carry them
  times={t['name'][-34:]:host.data('task.inspect',id=t['id'])['run']['times'] for t in tasks.values()}
  stamped=[k for k,v in times.items() if v['started'] and v['finished'] and v['finished']['epoch_s']>=v['started']['epoch_s']]
  assert len(stamped)==2 and sum(1 for v in times.values() if v['started'] is None)==2,times
  # verdicts from the store: no solve is started (the session has no experiment)
  def table(variant=None):
   d=host.call('requirement.evaluate',**({'variant':variant} if variant else {}))['data']
   return {it['name']:(it['verdict'],it['cases'][0]['value']['display'] if it.get('cases') and it['cases'][0].get('value') else None) for it in d['items']}
  variants={v['name']:v['id'] for v in host.data('variant.list',limit=32)['items']}
  baseline=table()
  assert baseline['Buckling factor at least 3, lateral tip load'][0]=='FAILS' and baseline['Collapse load factor at least 3, lateral tip load'][0]=='FAILS',baseline
  assert baseline['Buckling factor at least 3, axial compression (loaded end guided)'][0]=='MEETS',baseline   # the guided end gives the verdict the free end could not
  assert baseline['Collapse load factor at least 3, vertical tip load'][0]=='UNDETERMINED',baseline          # the levels disagree on what ends the path
  proposal=next(v for name,v in variants.items() if name.startswith('Proposal: Thinnest wall of the Box with a buckling factor of at least 3 in the two tip'))
  t=table(proposal)
  assert t['Buckling factor at least 3, lateral tip load'][0]=='MEETS' and t['Collapse load factor at least 3, lateral tip load'][0]=='FAILS',t   # 1.44 mm: the key finding of the phase
  collapse=next(v for name,v in variants.items() if 'collapse load factor' in name)
  assert table(collapse)['Collapse load factor at least 3, lateral tip load'][0]=='MEETS'
  assert host.data('project.unsaved')['unsaved'] is False
print('PASS the Phase 25A demo project: 13 studies, 4 task runs (two with real times), verdicts from the result store without a solve: 1.44 mm meets buckling and fails collapse, 1.94 mm meets collapse')
