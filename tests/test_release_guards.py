"""Public API regressions for verdict identity, conflicting densities and saved thermal evidence."""
from pathlib import Path
import shutil
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
from tools.validation.nafems_t4 import build
from labclient import LabHost, LabError

exe = sys.argv[1] if len(sys.argv) > 1 else 'build/release/labctl'


def strip(out):
    path = shutil.copytree(root / 'tests/fixtures/task/strip.lab', out / 'strip.lab')
    with LabHost(exe, path) as h:
        h.open_session('Test verdict guards')
        d = h.data
        d('draft.create')
        other = h.call('part.create', name='Other')['result_id']
        d('parameter.set', id='4', expression='3 mm')
        d('verification.study.run', id='16', compute='cpu')
        try:
            d('requirement.set', id='18', target=other)
        except LabError as error:
            assert error.code == 'INVALID_ARGUMENT' and 'outside study' in str(error), error
        else:
            raise AssertionError('unrelated target accepted')
        d('verification.study.set', id='16', name='renamed')
        assert d('requirement.evaluate', id='18')['items'][0]['verdict'] == 'MEETS'
        d('verification.study.set', id='16', ratio=1.5)
        assert d('requirement.evaluate', id='18')['items'][0]['verdict'] == 'NOT_EVALUATED'
        d('requirement.set', id='19', limit=.25)
        assert d('requirement.evaluate', id='19')['items'][0]['verdict'] == 'FAILS'
        base = h.call('material.set', name='Light', density=2700)['result_id']
        material = h.call('structural.material.set', version=1, material=base, young=70e9, poisson=.3,
                          reference_temperature=293.15, provenance='test')['result_id']
        study = h.call('structural.study.set', version=1, name='Second', type=0, size=.01, minimum_size=1e-7,
                       tolerance=1e-8, iterations=40000, modes=1)['result_id']
        d('structural.region.set', study=study, part='1', material=material, temperature=293.15)
        mass = d('requirement.evaluate', id='19')['items'][0]
        assert mass['verdict'] == 'NOT_EVALUATED' and 'conflicting' in mass['cases'][0]['why_text'], mass


def heat(out):
    h, study = build(exe, out, .1)
    with h:
        h.open_session('Temperature evidence')
        h.data('draft.create')
        ev = h.call('verification.study.set', version=1, target=study, domain=1, kind=0, levels=3, metric=0,
                    initial=.2, ratio=2., duration=1, absolute_tolerance=1e-9, relative_tolerance=.03, name='Max')['result_id']
        req = h.call('requirement.set', version=1, name='Temp', target='1', quantity=4, sense=0, limit=400, unit='K',
                     count=1, study=[study], evidence=[ev])['result_id']
        h.data('verification.study.run', id=ev, compute='cpu')
        assert h.data('requirement.evaluate', id=req)['items'][0]['verdict'] == 'MEETS'
        h.data('draft.commit')
        h.open_session('Save')
        h.data('project.save')
        assert h.data('result.list')['items'][0]['validity']['producer_current']
        path = h.project
    with LabHost(exe, path) as reopened:
        reopened.open_session('Reopen')
        assert reopened.data('requirement.evaluate', id=req)['items'][0]['verdict'] == 'MEETS'


(root / 'tmp').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=root / 'tmp') as tmp:
    strip(Path(tmp))
    heat(Path(tmp))
print('PASS target membership, rename, control edit, mass ambiguity, thermal reopen')
