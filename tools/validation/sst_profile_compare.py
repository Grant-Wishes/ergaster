"""Compare long SST channel profiles with the checked-in original DNS samples.
Run after test_sst --refinement; no fitting, solver or online dependency.
"""
from pathlib import Path
import bisect, csv, json, math
reference=[]
for line in Path('tests/fixtures/fluid/channel180-dns.txt').read_text().splitlines():
    if line and not line.startswith('#'):
        y,yp,u=map(float,line.split());reference.append((y,u))
records=[]
for n in (128,192,256):
    path=Path(f'build/sst-channel-{n}.csv')
    assert path.exists(), f'Missing refinement profile: {path}; run test_sst --refinement'
    with path.open() as source:
        rows=list(csv.DictReader(source))
    y=[0]+[float(r['y']) for r in rows]+[1]
    velocity=[0]+[float(r['u']) for r in rows]+[float(rows[-1]['u'])]
    assert all(math.isfinite(v) for v in y+velocity) and all(a<b for a,b in zip(y,y[1:]))
    errors=[]
    for point,expected in reference:
        i=min(len(y)-2,max(0,bisect.bisect_right(y,point)-1))
        value=velocity[i]+(velocity[i+1]-velocity[i])*(point-y[i])/(y[i+1]-y[i])
        errors.append(value-expected)
    error_norm=reference_norm=0
    for i in range(1,len(reference)):
        width=reference[i][0]-reference[i-1][0]
        error_norm+=width*(errors[i]**2+errors[i-1]**2)/2
        reference_norm+=width*(reference[i][1]**2+reference[i-1][1]**2)/2
    relative=math.sqrt(error_norm/reference_norm)
    record=dict(wall_cells=n,relative_profile_L2=relative,max_absolute_velocity_error=max(map(abs,errors)),samples=len(reference),reference='Moser Kim Mansour 1999 Re_tau=178.12',method='SST interpolated at original DNS samples; trapezoidal norm; symmetry endpoint extension')
    print(json.dumps(record));records.append(record)
    assert relative<.1, 'Profile differs by more than the declared 10% model-comparison bound'
assert records, 'Run the long SST channel benchmark first'
Path('build/phase15-sst-profile-comparison.json').write_text(json.dumps(records,indent=2)+'\n')
