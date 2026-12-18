import json, math, argparse
from pathlib import Path
parser=argparse.ArgumentParser()
parser.add_argument('directory',type=Path)
parser.add_argument('--prefix',default='')
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
root=args.directory
names=['box-full-cut','box-directional','box-pad-directional','i-directional','channel-directional','box-pad-mixed','i-mixed','channel-mixed','box-pad-aligned-directional','box-pad-aligned-mixed']
def norm(a):return math.sqrt(sum(x*x for x in a))
def delta(a,b):return norm([x-y for x,y in zip(a,b)])/max(norm(b),1e-30)
out={'scope':'diagnostic comparisons only; selected metrics never replace raw peaks; no general certificate','cut_comparison_tolerance':.03,'fixtures':{}}
for name in names:
 rows=[json.loads(x) for x in (root/(args.prefix+name+'.jsonl')).read_text().splitlines()]
 record={'reference_status':'SUPERSEDED_NONCONFORMING_SUPPORT' if name in ('box-pad-directional','box-pad-mixed') else 'independent refinement evidence below','full_solves':len([x for x in rows if x['kind']=='full'])//2,'local_solves':len([x for x in rows if x['kind']=='local']),'roles':{}}
 for role in (0,1):
  fine=sorted([x for x in rows if x['kind']=='local' and x['parent']==1 and x['role']==role and x['h']==.003],key=lambda x:x['cut'])
  if not fine:continue
  ref=sorted([x for x in rows if x['kind']=='full' and x['role']==role],key=lambda x:-x['h'])
  ev=[x for x in rows if x['kind']=='evidence' and x['role']==role]
  coarse=sorted([x for x in rows if x['kind']=='local' and x['parent']==0 and x['role']==role and x['h']==.003],key=lambda x:x['cut'])
  cuts=[{'cut':a['cut'],'stress_vs_far':abs(a['stress']/fine[-1]['stress']-1),'u_vs_far':delta(a['u'],fine[-1]['u'])} for a in fine]
  stable=len(cuts)==3 and max(cuts[1]['stress_vs_far'],cuts[1]['u_vs_far'])<.03
  for c in cuts:
   c['recommendation']='CUT_TOO_CLOSE' if c['cut']==0 and stable and max(c['stress_vs_far'],c['u_vs_far'])>.03 else 'CUT_ACCEPTABLE' if stable else 'CUT_SENSITIVE'
   c['scope']='measured comparison of tested cuts; not proof or universal distance'
  record['roles'][str(role)]={
   'reference_last_stress_change':abs(ref[-1]['stress']/ref[-2]['stress']-1),
   'reference_last_u_change':delta(ref[-1]['u'],ref[-2]['u']),
   'max_stress_reference_error':max(x['stress_reference_error'] for x in fine),
   'max_u_reference_error':max(x['u_reference_error'] for x in fine),
   'global_mesh_stress_change':max(abs(a['stress']/b['stress']-1) for a,b in zip(coarse,fine)),
   'global_mesh_u_change':max(delta(a['u'],b['u']) for a,b in zip(coarse,fine)),
   'max_force_error':max(x['force_error'] for x in fine), 'max_moment_error':max(x['moment_error'] for x in fine),
   'fine_parent_cuts':fine,'cut_study':cuts,'local_numerical_evidence':ev,
   'verified_local_sequences':sum(x['verified'] for x in ev), 'required_local_sequences':6,
   'matrix':[x for x in rows if x['kind']=='local' and x['role']==role and x['cut']==1],
   'status':'UNVERIFIED; independent general-use gate remains NO'}
 out['fixtures'][name]=record
args.output.write_text(json.dumps(out,indent=2)+'\n')
for name,r in out['fixtures'].items():
 for role,v in r['roles'].items():
  print(name,role,'reference %',*[round(100*v[k],3) for k in ('max_stress_reference_error','max_u_reference_error','max_force_error','max_moment_error')], 'verified',v['verified_local_sequences'],'/',v['required_local_sequences'],'cuts',[c['recommendation'] for c in v['cut_study']])
