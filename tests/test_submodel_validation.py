"""Independent axes cannot be replaced by duplicate or incomplete local refinements."""
import copy
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/autodesign'))
from submodel_validation import assess
assert assess([],0)['status']=='LOCAL_REFINEMENT_UNVERIFIED'
assert assess([{'kind':'full','role':0}]*3,0)['status']=='LOCAL_REFINEMENT_UNVERIFIED'
rows=[dict(kind='full',role=0,h=h,stress=100) for h in (4,2,1)]
for parent in range(2):
    for cut in range(3):
        for h in (4,2,1):
            rows.append(dict(kind='local',role=0,parent=parent,cut=cut,h=h,stress=100,u=[1,2,3],
                             stress_reference_error=.01,u_reference_error=.01,force_error=1e-8,moment_error=1e-8,
                             raw_peak=200,hypothetical=True,junction_nodes=0,mapping_jump_m=0,discrete_interface=True))
        rows.append(dict(kind='evidence',role=0,parent=parent,cut=cut,ok=True,verified=True))
assert assess(rows,0)['status']=='SUBMODEL_VERIFIED'
def changed(status, predicate, **updates):
    altered=copy.deepcopy(rows)
    for row in altered:
        if predicate(row):row.update(updates)
    assert assess(altered,0)['status']==status
changed('JUNCTION_MAPPING_UNVERIFIED',lambda r:r['kind']=='local',junction_nodes=1)
changed('TRANSFER_EQUILIBRIUM_FAILED',lambda r:r['kind']=='local',force_error=.06)
changed('GLOBAL_BOUNDARY_UNCONVERGED',lambda r:r['kind']=='local' and r['parent']==0,stress=110)
changed('CUT_LOCATION_SENSITIVE',lambda r:r['kind']=='local' and r['cut']==0,stress=110)
changed('LOCAL_REFINEMENT_UNVERIFIED',lambda r:r['kind']=='evidence',verified=False)
changed('FULL_SOLID_REFERENCE_UNVERIFIED',lambda r:r['kind']=='local',stress_reference_error=.1)
changed('LOCAL_REFINEMENT_UNVERIFIED',lambda r:r['kind']=='local',cut=0)
changed('LOCAL_REFINEMENT_UNVERIFIED',lambda r:r['kind']=='local',stress=float('nan'))
changed('LOCAL_REFINEMENT_UNVERIFIED',lambda r:r['kind']=='local' and r['parent']==0,h=.1)
print('PASS independent submodel error budgets and incomplete/failed closure gates')
