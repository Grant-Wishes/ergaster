"""Public protocol, Phase 24B: requirements, verdicts, variants, display strings. The bracket of examples/structural-bracket.labscript is the model; every number the API returns about a
requirement is checked against an independent computation: the mass against volume times density, the band and the verdict of a real refinement study against certification.py (AutoDesign,
unchanged) fed with the same levels, the display strings against the digits rule of docs/DISPLAY_FORMATTING.md."""
import json
import math
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "autodesign"))
import certification as C   # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else 'build/release/labctl'
subprocess.run([exe, '--script', 'examples/structural-bracket.labscript'], check=True, stdout=subprocess.DEVNULL)
audit = []
with subprocess.Popen([exe, 'serve', '--load', 'build/structural-bracket.lab', '--stdio'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as host:
    def raw(method, **params):
        req = {'jsonrpc': '2.0', 'id': len(audit) + 1, 'method': method, 'params': {'api_version': 2, **params}}
        host.stdin.write(json.dumps(req) + '\n'); host.stdin.flush()
        r = json.loads(host.stdout.readline()); audit.append((req, r)); return r

    def rpc(method, **params):
        r = raw(method, **params); assert 'error' not in r, r; return r['result']
    token = rpc('session.create', goal='Requirements, verdicts and variants of the bracket', permissions=63, max_calls=200, max_experiments=8, timeout=900)['session']

    def call(tool, expected=None, **arguments):
        params = dict(session=token, name=tool, arguments=arguments)
        if expected is not None:
            params['expected_revision'] = expected
        return rpc('tools.call', **params)

    def refused(tool, code, **arguments):
        r = raw('tools.call', session=token, name=tool, arguments=arguments)
        assert 'error' in r and r['error']['data']['code'] == code, r
        return r['error']

    # ---- discovery: the tools exist, with schemas, permissions and the right mutating classification
    for name, permission, mutating in (('requirement.set', 2, True), ('requirement.list', 1, False), ('requirement.inspect', 1, False), ('requirement.delete', 2, True), ('requirement.evaluate', 1, False),
                                      ('requirement.attention', 1, False), ('requirement.parse_limit', 1, False), ('variant.set', 2, True), ('variant.list', 1, False), ('variant.delete', 2, True),
                                      ('variant.promote', 2, True), ('variant.compare', 1, False)):
        d = rpc('tools.describe', name=name)
        assert d['permissions'] == permission and d['mutating'] == mutating, (name, d)
    assert 'variant' in rpc('tools.describe', name='structural.solve')['input_schema']['properties']
    assert rpc('api.info')['document_version'] == 20

    call('draft.create')
    study = call('structural.study.list')['data']['items'][0]['id']
    assert call('structural.study.inspect', id=study)['data']['items'][0]['type'] == 0

    # ---- the units of a limit
    parsed = call('requirement.parse_limit', quantity=1, text='2 mm')['data']
    assert parsed['limit'] == 0.002 and parsed['unit'] == 'mm' and parsed['display'] == '2 mm', parsed
    assert call('requirement.parse_limit', quantity=0, text='184 MPa')['data']['limit'] == 184e6
    assert call('requirement.parse_limit', quantity=4, text='75 C')['data']['limit'] == 348.15
    wrong = refused('requirement.parse_limit', 'INVALID_ARGUMENT', quantity=0, text='10 mm')
    assert 'Pa' in json.dumps(wrong), wrong                                                         # the error names the units that fit
    refused('requirement.parse_limit', 'INVALID_ARGUMENT', quantity=0, text='184')

    # ---- a displacement requirement before anything is solved
    displacement = call('requirement.set', version=1, quantity=1, qualifier=0, sense=0, limit_source=0, limit=0.002, unit='mm', count=1, study=[study], evidence=['0'],
                        name='Tip deflection at most 2 mm')['result_id']
    listing = call('requirement.list')['data']
    assert listing['total'] == 1 and listing['items'][0]['study'][:2] == [study, '0'] and listing['items'][0]['unit'] == 'mm'
    e0 = call('requirement.evaluate')['data']
    assert e0['counts']['not_evaluated'] == 1 and e0['items'][0]['verdict'] == 'NOT_EVALUATED' and e0['items'][0]['cases'][0]['why'] == 'NO_RESULT'
    assert e0['items'][0]['confidence']['level'] == 'NOT_ASSESSED'
    attention = call('requirement.attention')['data']
    assert attention['attention'] == [] and attention['not_evaluated'][0]['id'] == displacement and attention['counts']['not_evaluated'] == 1

    # ---- one solve: a value, never a verdict
    solved = call('structural.solve', id=study)['data']
    e1 = call('requirement.evaluate', id=displacement)['data']['items'][0]
    case = e1['cases'][0]
    assert e1['verdict'] == 'UNDETERMINED' and case['why'] == 'NO_EVIDENCE' and case['confidence']['level'] == 'INDICATIVE', e1
    assert case['value']['value'] == solved['maximum_displacement_m'] and case['band'] is None and case['value_vs_limit']['is_a_verdict'] is False
    assert case['value_vs_limit']['within'] == (solved['maximum_displacement_m'] <= 0.002)
    assert case['value']['significant'] == 4 and case['value']['display'].endswith('m'), case['value']                     # no band: the four digits of a computed response
    scope = {s['code'] for s in case['scope']['not_verified']}
    assert 'not_discretization_error' in scope and 'not_other_load_cases' in scope and 'not_yield' in scope, scope
    assert 'holds' not in e1['title'].lower() and 'undetermined' in e1['title'], e1['title']

    # ---- a refinement study carries the evidence: the verdict is the conservative one, identical to AutoDesign's on the same levels
    definition = dict(version=1, target=study, source='0', domain=0, kind=0, levels=3, metric=0, initial=.02, ratio=2, duration=1, absolute_tolerance=1e-12, relative_tolerance=.025,
                      name='Bracket tip displacement')
    verification = call('verification.study.set', **definition)['result_id']
    evidenced = call('requirement.set', version=1, quantity=1, qualifier=0, sense=0, limit_source=0, limit=0.002, unit='mm', count=1, study=[study], evidence=[verification],
                     name='Tip deflection at most 2 mm, with evidence')['result_id']
    refused('requirement.set', 'INVALID_ARGUMENT', version=1, quantity=2, sense=1, limit=3, count=1, study=[study], evidence=[verification], name='A buckling factor of a static study')
    refused('requirement.set', 'INVALID_ARGUMENT', version=1, quantity=0, qualifier=0, sense=0, limit=1e8, unit='MPa', count=1, study=[study], evidence=[verification], name='Stress with displacement evidence')
    evidence = call('verification.study.run', id=verification)['data']
    levels = evidence['levels']
    sense_limit = 0.002
    for limit in (sense_limit, 5e-6, 1.0):
        call('requirement.set', id=evidenced, version=1, quantity=1, qualifier=0, sense=0, limit_source=0, limit=limit, unit='mm', count=1, study=[study], evidence=[verification],
             name='Tip deflection at most 2 mm, with evidence')
        got = call('requirement.evaluate', id=evidenced)['data']['items'][0]
        record = {'ok': True, 'evidence': {'levels': [{'resolution': l['resolution'], 'value': l['value'], 'converged': l['converged'], 'residual': l['residual'], 'solver_tolerance': l['solver_tolerance']} for l in levels],
                                           'trend': evidence['trend'], 'criterion_met': evidence['criterion_met'], **({'GCI_absolute': evidence['GCI_absolute']} if 'GCI_absolute' in evidence else {})}}
        gate = C.numeric_gate(record, limit, True, magnitude=True)
        expected = {C.PASS: 'MEETS', C.FAIL: 'FAILS', C.UNVERIFIED: 'UNDETERMINED'}[gate['status']]
        assert got['verdict'] == expected, (limit, got['verdict'], gate, got['cases'][0])
        c = got['cases'][0]
        if 'conservative' in gate:
            assert math.isclose(c['conservative']['value'], gate['conservative'], rel_tol=1e-12) and math.isclose(c['band']['value'], gate['band'], rel_tol=1e-12), (c, gate)
            assert math.isclose(c['value']['value'], abs(levels[-1]['value']), rel_tol=1e-12)
            assert c['band']['display'].startswith('±') and c['value']['significant'] <= 4
            assert c['value']['significant'] == max(1, min(4, math.floor(-math.log10(c['band']['value'] / c['value']['value']) + 1e-9) + 1)) if c['band']['value'] < c['value']['value'] else c['value']['significant'] == 1
        assert c['evidence'] == verification and c['levels'] == 3
        if expected == 'MEETS':
            assert c['margin']['kind'] == 'ratio' and c['margin']['value']['value'] > 1 and c['margin']['low']['value'] <= c['margin']['value']['value'] <= c['margin']['high']['value']
        assert c['confidence']['level'] in ('NOT_ASSESSED', 'INDICATIVE', 'CONVERGED', 'VERIFIED') and c['confidence']['text'].startswith(c['confidence']['level'])
        assert got['confidence']['level'] == c['confidence']['level'] and got['confidence']['text'] == c['confidence']['text'] and got['confidence']['case'] == 0     # the sentence is at the requirement too: nobody digs into the cases for the common one
    outcomes = {call('requirement.evaluate', id=evidenced)['data']['items'][0]['verdict']}

    # ---- the mass of the definition: exact, from the evaluated solid and the declared density, no solve
    steel = 7800.0
    thickness = call('parameter.inspect', id='2')['data']['items'][0]['expression']
    assert thickness == '15 mm'
    mass_exact = steel * 0.15 * 0.010 * 0.015
    part = '1'                                                                                         # the only Part of the bracket
    mass_ok = call('requirement.set', version=1, quantity=5, sense=0, limit_source=0, limit=0.2, unit='kg', count=0, target=part, name='Mass at most 0.2 kg')['result_id']
    mass_bad = call('requirement.set', version=1, quantity=5, sense=0, limit_source=0, limit=0.1, unit='kg', count=0, target=part, name='Mass at most 0.1 kg')['result_id']
    mass_edge = call('requirement.set', version=1, quantity=5, sense=0, limit_source=0, limit=mass_exact, unit='kg', count=0, target=part, name='Mass at most its own mass')['result_id']
    for rid, verdict in ((mass_ok, 'MEETS'), (mass_bad, 'FAILS'), (mass_edge, 'UNDETERMINED')):
        item = call('requirement.evaluate', id=rid)['data']['items'][0]
        c = item['cases'][0]
        assert item['verdict'] == verdict, (rid, item)
        assert math.isclose(c['value']['value'], mass_exact, rel_tol=1e-9) and c['confidence']['level'] == 'VERIFIED' and c['levels'] == 0 and c['why'] in ('NONE', 'BAND_STRADDLES')
        assert 'mass_of_definition' in {s['code'] for s in c['scope']['verified']}
    assert call('requirement.evaluate', id=mass_ok)['data']['items'][0]['cases'][0]['value']['display'] == '175.500 g'   # six digits: the band is the kernel tolerance, so the zeros are resolution

    # ---- the attention list: failing first, then undetermined; met and not evaluated are counted apart
    att = call('requirement.attention')['data']
    assert att['counts']['fails'] >= 1 and att['attention'][0]['verdict'] == 'FAILS' and att['attention'][0]['id'] == mass_bad and att['attention'][0]['rank'] == 1
    seen_undetermined = False
    for item in att['attention']:
        assert not (seen_undetermined and item['verdict'] == 'FAILS'); seen_undetermined |= item['verdict'] == 'UNDETERMINED'
    assert all(item['id'] != mass_ok for item in att['attention'])
    page = call('requirement.evaluate', offset=1, limit=2)['data']
    assert len(page['items']) == 2 and page['total'] == att['counts']['requirements']

    # ---- editing the definition makes every result stale: the engine refuses to judge it
    call('parameter.set', id='2', expression='12 mm')
    stale = call('requirement.evaluate', id=evidenced)['data']['items'][0]['cases'][0]
    assert stale['stale'] and stale['why'] == 'STALE' and stale['confidence']['level'] == 'NOT_ASSESSED' and call('requirement.evaluate', id=displacement)['data']['items'][0]['cases'][0]['why'] == 'STALE'
    call('parameter.set', id='2', expression='15 mm')
    again = call('requirement.evaluate', id=evidenced)['data']['items'][0]['cases'][0]
    assert again['why'] != 'STALE' and not again['stale']                                              # the same definition again: the same results are valid again
    # a requirement edit never makes a result stale
    call('requirement.set', id=displacement, version=1, quantity=1, qualifier=0, sense=0, limit_source=0, limit=0.003, unit='mm', count=1, study=[study], evidence=['0'], name='Tip deflection at most 3 mm')
    assert call('requirement.evaluate', id=displacement)['data']['items'][0]['cases'][0]['why'] == 'NO_EVIDENCE'

    # ---- variants
    variant = call('variant.set', version=1, count=1, parameter=['2'], expression=['12 mm'], name='12 mm bracket', note='thinner arm')['result_id']
    assert call('variant.list')['data']['items'][0]['expression'][0] == '12 mm'
    refused('variant.set', 'INVALID_ARGUMENT', version=1, count=1, parameter=['2'], expression=['5 deg'], name='Wrong dimension')
    refused('variant.set', 'INVALID_ARGUMENT', version=1, count=1, parameter=['99999'], expression=['5 mm'], name='Ghost parameter')
    cmp0 = call('variant.compare', id=evidenced)['data']
    assert [s['name'] for s in cmp0['subjects']] == ['Baseline', '12 mm bracket'] and all(s['state'] == 'ok' for s in cmp0['subjects'])
    assert cmp0['subjects'][1]['changes'][0]['name'] == 'thickness' and cmp0['subjects'][1]['changes'][0]['baseline'] == '15 mm' and cmp0['subjects'][1]['changes'][0]['variant'] == '12 mm'
    assert math.isclose(cmp0['subjects'][1]['mass_change']['relative'], -0.2, rel_tol=1e-9) and math.isclose(cmp0['subjects'][1]['mass']['value'], steel * 0.15 * 0.010 * 0.012, rel_tol=1e-9)
    rows = {r['subject']: r for r in cmp0['requirements'][0]['rows']}
    assert rows['0']['state'] == 'ok' and rows[variant]['state'] == 'missing', rows                     # the baseline has its evidence, the variant has nothing yet and the comparison solves nothing
    # solve the variant on its own definition: same tool, optional variant
    variant_evidence = call('verification.study.run', id=verification, variant=variant)['data']
    cmp1 = call('variant.compare', id=evidenced)['data']
    rows = {r['subject']: r for r in cmp1['requirements'][0]['rows']}
    assert rows[variant]['state'] == 'ok' and rows['0']['state'] == 'ok', rows
    assert rows[variant]['value']['value'] > rows['0']['value']['value']                               # a thinner arm deflects more
    assert variant_evidence['levels'][-1]['value'] > evidence['levels'][-1]['value']
    judged = call('requirement.evaluate', id=evidenced, variant=variant)['data']['items'][0]['cases'][0]
    assert judged['why'] != 'NO_RESULT' and judged['levels'] == 3 and not judged['stale']
    # what the baseline sees is untouched by solving a variant
    assert call('requirement.evaluate', id=evidenced)['data']['items'][0]['cases'][0]['levels'] == 3

    # ---- promotion: one edit, the former baseline kept, undo and redo through the project history
    promoted = call('variant.promote', id=variant)['data']
    assert promoted['former_baseline_kept'] is True
    assert call('parameter.inspect', id='2')['data']['items'][0]['expression'] == '12 mm'
    names = [v['name'] for v in call('variant.list')['data']['items']]
    assert len(names) == 1 and names[0].startswith('Baseline r')
    committed = call('draft.commit')
    assert call('session.inspect')['data']['status'] == 'APPLIED'
    undone = call('project.undo', expected=committed['current_revision'])
    # the draft was ONE candidate: its commit is one history entry, so the undo takes back the requirements, the variant and the promotion together
    assert call('parameter.inspect', id='2')['data']['items'][0]['expression'] == '15 mm' and call('variant.list')['data']['total'] == 0 and call('requirement.list')['data']['total'] == 0
    call('project.redo', expected=undone['current_revision'])
    assert call('parameter.inspect', id='2')['data']['items'][0]['expression'] == '12 mm'
    assert [v['name'].startswith('Baseline r') for v in call('variant.list')['data']['items']] == [True] and call('requirement.list')['data']['total'] >= 5
    call('project.save')
    host.stdin.close(); assert host.wait(timeout=20) == 0

# ---- the saved project: requirements and variants are in the manifest, LAB 20
manifest = Path('build/structural-bracket.lab/manifest').read_text()
assert manifest.startswith('LAB 20\n') and 'REQUIREMENT ' in manifest and 'VARIANT ' in manifest and 'VARIANT_OVERRIDE ' in manifest
with subprocess.Popen([exe, 'serve', '--load', 'build/structural-bracket.lab', '--stdio'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as host:
    def second(method, **params):
        host.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': method, 'params': {'api_version': 2, **params}}) + '\n'); host.stdin.flush()
        r = json.loads(host.stdout.readline()); assert 'error' not in r, r; return r['result']
    t = second('session.create', goal='read back', permissions=1, max_calls=20, timeout=60)['session']
    listing = second('tools.call', session=t, name='requirement.list', arguments={})['data']
    assert listing['total'] >= 5 and any(i['name'] == 'Mass at most 0.2 kg' for i in listing['items'])
    host.stdin.close(); assert host.wait(timeout=10) == 0
# ---- an agent's proposal saved as a variant (draft.save_as_variant): an EDIT of the draft, the candidate becomes "add this variant", the session ends APPLIED / REJECTED like any other
subprocess.run([exe, '--script', 'examples/structural-bracket.labscript'], check=True, stdout=subprocess.DEVNULL)
with subprocess.Popen([exe, 'serve', '--load', 'build/structural-bracket.lab', '--stdio'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as host:
    def raw2(method, **params):
        host.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': method, 'params': {'api_version': 2, **params}}) + '\n'); host.stdin.flush()
        return json.loads(host.stdout.readline())

    def sess(goal):
        r = raw2('session.create', goal=goal, permissions=63, max_calls=100, timeout=300)
        assert 'error' not in r, r
        token = r['result']['session']

        def call(tool, **arguments):
            r = raw2('tools.call', session=token, name=tool, arguments=arguments); assert 'error' not in r, (tool, r); return r['result']

        def refused(tool, code, **arguments):
            r = raw2('tools.call', session=token, name=tool, arguments=arguments); assert 'error' in r and r['error']['data']['code'] == code, (tool, r); return r['error']
        return call, refused
    # a proposal: thickness 11 mm in the draft; saved as a variant; applied
    call, refused = sess('Propose a thinner arm and keep it as a variant')
    call('draft.create'); call('parameter.set', id='2', expression='11 mm')
    saved = call('draft.save_as_variant', name='11 mm proposal', note='thinner arm proposed by the agent')['data']
    assert saved['overrides'] == 1 and saved['parameters'][0]['baseline'] == '15 mm' and saved['parameters'][0]['variant'] == '11 mm'
    assert call('parameter.inspect', id='2')['data']['items'][0]['expression'] == '15 mm'              # the baseline value is back in the draft
    kept = call('variant.inspect', id=saved['variant'])['data']['items'][0]
    assert kept['name'] == '11 mm proposal' and kept['expression'][0] == '11 mm' and kept['note'].startswith('thinner')
    assert [(c['operation'], c['record']) for c in call('draft.diff')['data']['changes']] == [('CREATE', 'variant')]   # the candidate adds a variant; the parameter is not among the changes
    call('draft.commit')
    assert call('session.inspect')['data']['status'] == 'APPLIED'                                      # no new state: the machine of Phase 24A is untouched
    refused('draft.save_as_variant', 'INVALID_SESSION_STATE', name='again')                            # a finished session reviews no second candidate
    # the same proposal, discarded: nothing reaches the project
    call2, refused2 = sess('A proposal that is rejected')
    call2('draft.create'); call2('parameter.set', id='2', expression='9 mm'); call2('draft.save_as_variant', name='9 mm rejected')
    call2('draft.discard')
    assert call2('session.inspect')['data']['status'] == 'REJECTED'
    names = [v['name'] for v in call2('variant.list')['data']['items']]
    assert names == ['11 mm proposal'], names                                                           # only the applied one exists; the baseline is untouched
    assert call2('parameter.inspect', id='2')['data']['items'][0]['expression'] == '15 mm'
    # what a variant cannot hold is never dropped in silence
    call3, refused3 = sess('A proposal with more than parameters')
    call3('draft.create'); refused3('draft.save_as_variant', 'CONFLICT', name='nothing changed')
    call3('parameter.set', id='2', expression='10 mm'); call3('entity.rename', id='1', name='Renamed arm')
    err = refused3('draft.save_as_variant', 'CONFLICT', name='mixed'); assert 'other than parameter expressions' in err['message'], err
    assert call3('parameter.inspect', id='2')['data']['items'][0]['expression'] == '10 mm'             # the draft is exactly as it was
    refused3('draft.save_as_variant', 'INVALID_ARGUMENT', name='')
    call3('draft.discard')
    call4, refused4 = sess('A proposal that creates a parameter')
    call4('draft.create'); call4('parameter.set', id='2', expression='10 mm'); call4('parameter.set', part='1', name='extra', kind=1, expression='3 mm')
    err = refused4('draft.save_as_variant', 'CONFLICT', name='creates'); assert 'creates a parameter' in err['message'], err
    call4('draft.discard')
    host.stdin.close(); assert host.wait(timeout=20) == 0

Path('build/requirement-agent-audit.json').write_text(json.dumps(audit, indent=2) + '\n')
print('PASS requirements through the Engineering API v2: units, verdicts equal to certification.py on a real refinement study, exact mass, attention order, stale results, variants (compare without solving, solve by variant, promote, undo/redo, a proposal saved as a variant and applied or rejected), manifest LAB 20')
