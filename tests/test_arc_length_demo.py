"""The arc-length demo project (examples/nonlinear-arc-length-demo.lab) opens and solves with labctl on the CPU, and shows what its documentation says:
the strip bifurcates at the Euler load and has stable post-buckling branches; the imperfect strip has no critical point; the box under a tip load has none up to
1.5 times the linear factor; the box in axial compression has a cluster of two critical points 4 % apart."""
import math,shutil,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/autodesign'))
from labclient import LabHost
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
(ROOT/'tmp').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT/'tmp') as temp:
 project=Path(temp)/'demo.lab';shutil.copytree(ROOT/'examples/nonlinear-arc-length-demo.lab',project)
 manifest=(project/'manifest').read_text();assert manifest.startswith('LAB 20\n'),'the checked-in project must be in the current format'
 with LabHost(exe,project,'arc-length-demo',compute='cpu',solve_timeout=600) as host:
  host.open_session('Open and solve the arc-length demo project');host.call('draft.create')
  studies={item['name']:item['id'] for item in host.data('structural.study.list')['items']}
  assert len(studies)==10 and 'Box 139.104 g vertical tip load, linear static' in studies,studies   # the nine studies of Phase 23H and the static study that carries the stress requirement of Phase 24B
  def run(title):
   r=host.data('structural.solve',id=studies[title],compute='cpu');return r,r['nonlinear']['arc_length']
  r,a=run('Strip perfect, arc length, both secondary branches')
  assert r['complete'] and r['termination']=='LAMBDA_TARGET' and a['critical_point_count']==1 and a['critical_points'][0]['type']=='SIMPLE_BIFURCATION',a
  assert abs(a['critical_points'][0]['load_factor']-1)<.01 and [b['status'] for b in a['branches']]==['OK','OK','OK'],a['branches']
  r,a=run('Strip perfect, arc length, fundamental path only')
  assert a['critical_point_count']==1 and len(a['branches'])==1 and r['nonlinear']['stability']['unstable_increments']>0
  r,a=run('Strip imperfect (lateral tip force 0.1 %)')
  assert a['critical_point_count']==0 and r['nonlinear']['stability']['stable_path'] is True
  for title in ('Box 139.104 g lateral tip load, arc length','Box 139.104 g vertical tip load, arc length'):
   r,a=run(title);assert r['complete'] and a['critical_point_count']==0 and r['nonlinear']['stability']['stable_path'] is True,(title,a['critical_point_count'])
  host.call('draft.discard')
  host.open_session('Solve the box axial control case and a linear buckling study');host.call('draft.create')
  r,a=run('Box 139.104 g axial compression (control case), arc length')
  c=a['critical_points']
  assert r['complete'] and len(c)==2 and all(p['type']=='MULTIPLE_BIFURCATION' and p['eigenvalues']['near_degenerate'] for p in c),c
  assert abs(c[0]['load_factor']/29.493058-1)<.02 and abs(c[1]['load_factor']/30.717992-1)<.02 and abs(c[1]['load_factor']/c[0]['load_factor']-1)<.05,[p['load_factor'] for p in c]
  assert [b['status'] for b in a['branches']]==['OK'],'no branch is followed at a cluster'
  s=host.data('structural.solve',id=studies['Box 139.104 g lateral tip load, linear buckling'],compute='cpu')
  factors=host.data('structural.mode.list',id=s['id'])['buckling_factors']
  assert abs(factors[0]/2.935984-1)<1e-4,factors
  host.call('draft.discard')
print('PASS arc-length demo project: opens and solves; strip bifurcation and branches, no critical point for the box under tip loads, a cluster in axial compression')
