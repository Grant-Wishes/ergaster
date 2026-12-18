#!/usr/bin/env python3
"""Bounded Phase 20 acceptance: family-aware screening of ~48 designs, evidence-chain certification of a few finalists per family.

Never a full optimization. The fidelity ladder follows the family policy (policy.py):

  BOX            beam screens (validated), shell chain certifies, T10 comparison required;
  I, CHANNEL     shell F2 screens (the beam is advisory), promoted finalists are certified by the shell ladders (refinement, nominal stress,
                 tracked modal, tracked buckling cluster), T10 is used selectively on the lightest verified candidate.

Only the explicit gates of ``certification.certify`` can certify. Every candidate runs in its own host and one monotonic wall-clock deadline
covers every RPC, so a late finalist cannot silently overrun the budget.
"""
import argparse
import json
import math
import random
import threading
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import policy as POL
import problem as P
import screening
from bootstrap import bootstrap
from certification import certify, beam_advisory, t10_gate
from evaluator import Evaluator
from labclient import LabHost, LabError, failure_outcome
from moo import latin_hypercube

MIN_CERTIFICATION_SECONDS = 240      # do not start a finalist that cannot finish inside the remaining budget
COUNTS = {"box": 12, "ibeam": 18, "channel": 18}


def beam_screen(metrics, limits):
    """Beam-level screening margins (guidance for the box; advisory ranking for open sections, never a certificate)."""
    return {"deflection": (limits["delta_max"] - metrics["disp_z_m"]) / limits["delta_max"],
            "stress": (limits["sigma_allow"] - max(metrics["nominal_stress_z_Pa"], metrics["nominal_stress_y_Pa"])) / limits["sigma_allow"],
            "frequency": (metrics.get("f1_modal_Hz", metrics["f1_rayleigh_Hz"]) - limits["f_min"]) / limits["f_min"]}


def candidate_designs(key, family, count, fixtures):
    if key == "box":
        designs = [("A", fixtures["A"]), ("C", fixtures["C"])]
    else:
        designs = [("reference", dict(bf=40 if key == "ibeam" else 30, H=40, tw=3, tf=3))]
    bounds = [(30, 50), (35, 60), (1.4, 4), (1.4, 4)] if key == "box" else family.bounds()
    fill = latin_hypercube(max(0, count - len(designs)), bounds, random.Random(20))
    designs += [(f"lhs{i}", family.as_dict(x)) for i, x in enumerate(fill)]
    return designs


def choose_finalists(records, key, box_lightest, open_count):
    """Policy-driven finalists. Box: the documented reference C (regression of the 139.104 g candidate) and the lightest beam-feasible designs.
    Open sections: the reference design (documented behaviour, unless F2 already rejects it for a stated reason) and the lightest promoted designs,
    likely-feasible class first."""
    policy = POL.policy_for(key)
    if policy.screening_level == "F1":
        chosen = [r for r in records if r["label"] == "C" and "beam" in r]
        for r in sorted((r for r in records if r.get("beam_feasible") and r not in chosen), key=lambda r: r["beam"]["mass_kg"]):
            if len(chosen) >= 1 + box_lightest:
                break
            chosen.append(r)
        return chosen
    promoted = [r for r in records if r.get("promotion", {}).get("decision") in (screening.LIKELY, screening.UNCERTAIN)]
    order = {screening.LIKELY: 0, screening.UNCERTAIN: 1}
    promoted.sort(key=lambda r: (order[r["promotion"]["decision"]], r["beam"]["mass_kg"]))   # the CAD mass (sharp-corner section): the shell's wall overlap would distort the objective
    chosen = [r for r in promoted if r["label"] == "reference"]
    for r in promoted:
        if len(chosen) >= open_count:
            break
        if r not in chosen:
            chosen.append(r)
    return chosen


def audit_pairs(record, certification, bands):
    """F2 against the refined certification value for each screened quantity: was the error inside the calibrated one-sided band?"""
    gates = certification["gates"]
    refined = {"disp_v": gates.get("displacement_vertical", {}).get("fine"), "stress_v": gates.get("stress_nominal_support_vertical", {}).get("fine"),
               "stress_l": gates.get("stress_nominal_support_lateral", {}).get("fine"), "f1": gates.get("modal", {}).get("fine")}
    f2 = {name: value for name, value, _, _ in screening.screened_quantities(record["f2"], record["family"], record["design"], record["limits"])}
    out = {}
    for name, fine in refined.items():
        if not fine or name not in f2:
            continue
        error = (f2[name] - fine) / fine
        band = (bands or {}).get(name) or {}
        out[name] = {"f2": f2[name], "refined": fine, "relative_error": error,
                     "inside_band": band.get("higher") is not None and band.get("lower") is not None and -band["lower"] <= error <= band["higher"]}
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', default='build/cuda/labctl')
    parser.add_argument('--out', default='tmp/phase20/campaign')
    parser.add_argument('--compute', choices=('auto', 'cpu', 'cuda'), default='auto')
    parser.add_argument('--budget', type=float, default=2700, help='total wall-clock seconds')
    parser.add_argument('--box', type=int, default=COUNTS["box"])
    parser.add_argument('--ibeam', type=int, default=COUNTS["ibeam"])
    parser.add_argument('--channel', type=int, default=COUNTS["channel"])
    parser.add_argument('--box-lightest', type=int, default=1, help='lightest beam-feasible box designs certified besides the reference C')
    parser.add_argument('--open-finalists', type=int, default=3, help='finalists certified per open-section family (reference included)')
    parser.add_argument('--gpu-slots', type=int, default=2, help='concurrent device-heavy solves')
    parser.add_argument('--workers', type=int, default=4, help='concurrent certifications')
    parser.add_argument('--calibration', default=str(screening.CALIBRATION))
    args = parser.parse_args()
    if not math.isfinite(args.budget) or args.budget <= 0:
        parser.error("positive finite wall-clock budget required")
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    start = time.monotonic()
    deadline = start + args.budget
    limits = {"delta_max": P.DELTA_MAX_M, "f_min": P.F1_MIN_HZ, "sigma_allow": P.SIGMA_ALLOW}
    bands = screening.load_bands(args.calibration)
    result = dict(candidates=[], compute=args.compute, limits=limits, calibration=args.calibration, calibrated_families=sorted(bands),
                  scope='bounded acceptance; the family policy screens, explicit evidence-chain gates certify')
    fixtures = json.loads(Path('tests/fixtures/structural_solver_cases.json').read_text())['cases']
    summary = out / 'summary.json'
    lock = threading.Lock()
    slots = threading.Semaphore(args.gpu_slots)
    pending = []
    counts = {"box": args.box, "ibeam": args.ibeam, "channel": args.channel}
    contexts = {}

    def save():
        with lock:
            for _ in range(5):          # other families mutate their own records concurrently
                try:
                    text = json.dumps(result, indent=2, default=str) + '\n'
                    break
                except RuntimeError:
                    time.sleep(.05)
            else:
                return
            summary.write_text(text)

    def family_worker(key, family):
        """Screen the designs with the family's screening model; independent of the other families."""
        if time.monotonic() >= deadline:
            return
        policy = POL.policy_for(key)
        ids, base = bootstrap(args.exe, family, out / key)
        contexts[key] = (ids, base)
        records = []
        for index, (label, design) in enumerate(candidate_designs(key, family, counts[key], fixtures)):
            if time.monotonic() >= deadline:
                break
            record = dict(family=key, index=index, label=label, design=design, limits=limits, outcome='UNVERIFIED', stage='screening',
                          fidelity_policy={"beam": policy.beam_role, "screening": policy.screening_level})
            with lock:
                records.append(record)
                result['candidates'].append(record)
            try:
                with LabHost(args.exe, base, f"p20-{key}", request_timeout=300, solve_timeout=300, compute=args.compute, deadline=deadline) as host:
                    ev = Evaluator(host, ids)
                    record['beam'] = ev.evaluate(design, 'F1', modal=True)
                    record['screen'] = beam_screen(record['beam'], limits)
                    if policy.screening_level == "F1":
                        record['beam_feasible'] = all(margin >= 0 for margin in record['screen'].values())
                        record['promotion'] = {"decision": screening.LIKELY if record['beam_feasible'] else screening.UNCERTAIN, "role": policy.beam_role,
                                               "note": "the beam screens this family; it never certifies"}
                    else:
                        ev._ensure_budget(3)
                        f2 = ev.evaluate(design, 'F2')
                        f2.update(ev.modal(ev.level_for(design, 'F2'), modes=3))
                        record['f2'] = f2
                        record['promotion'] = screening.screen(f2, key, design, limits, bands.get(key))
                        record['beam_advisory'] = {"role": policy.beam_role, "beam_f1_modal_Hz": record['beam']['f1_modal_Hz'], "f2_f1_modal_Hz": f2['f1_modal_Hz'],
                                                   "beam_disp_z_m": record['beam']['disp_z_m'], "f2_disp_z_m": f2['disp_z_m'],
                                                   "note": "a beam/shell disagreement is not a failure for this family (no warping torsion, no shear-centre kinematics)"}
                        if record['promotion']['decision'] == screening.REJECT:
                            record.update(outcome='INFEASIBLE', stage='rejected at F2', reason='F2_' + record['promotion']['reasons'][0]['quantity'].upper())
            except LabError as err:
                record.update(outcome=failure_outcome(err.code), evaluation_failure=failure_outcome(err.code), error=str(err))
            print(key, index, label, record['outcome'], record.get('promotion', {}).get('decision'), round(time.monotonic() - start, 1), flush=True)
            save()
        finalists = choose_finalists(records, key, args.box_lightest, args.open_finalists)
        with lock:
            pending.extend((key, ids, base, record) for record in finalists)

    def certify_one(item):
        key, ids, base, record = item
        if deadline - time.monotonic() < MIN_CERTIFICATION_SECONDS:
            record['stage'] = 'not certified: remaining budget below the minimum certification time'
            return
        record['stage'] = 'certification'
        began = time.monotonic()
        record['certification'] = certify(args.exe, base, ids, record['design'], out / key / 'evidence', f"{key}-{record['label']}",
                                          compute=args.compute, gpu_slots=slots, timeout=900, deadline=deadline)
        record['certification_seconds'] = time.monotonic() - began
        record['outcome'] = record['certification']['outcome']
        record['reason'] = record['certification']['reason']
        if 'f2' in record:
            record['audit_pairs'] = audit_pairs(record, record['certification'], bands.get(key))
        print(key, record['label'], 'certification', record['outcome'], record['reason'], round(record['certification_seconds'], 1), flush=True)
        save()

    threads = [threading.Thread(target=family_worker, args=(key, family), name=key) for key, family in P.FAMILIES.items()]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    # Heaviest evidence chains first so the pool finishes together; each certification is an isolated set of hosts.
    pending.sort(key=lambda item: item[3].get('beam', {}).get('mass_kg', 0))   # thinnest (most expensive ladder) first
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        list(pool.map(certify_one, pending))
    # Selective solid on the lightest verified candidate of each open family, and the classified beam advisory of every verified candidate.
    for key in ("ibeam", "channel"):
        verified = sorted((r for r in result['candidates'] if r['family'] == key and r.get('certification', {}).get('verified')), key=lambda r: r['beam']['mass_kg'])
        if not verified or key not in contexts:
            continue
        ids, base = contexts[key]
        best = verified[0]
        remaining = deadline + 300 - time.monotonic()      # a started selective check may finish a little late
        try:
            if remaining > 60:
                best['selective_solid'] = t10_gate(args.exe, base, ids, best['design'], 300, args.compute, slots, time.monotonic() + max(remaining, 60), result['limits'],
                                                   workdir=out / key / 'evidence', tag=f"{key}-{best['label']}-selective")
        except LabError as err:
            best['selective_solid'] = {"status": failure_outcome(err.code), "detail": str(err)}
    for r in result['candidates']:
        if r['family'] in ("ibeam", "channel") and r.get('certification') and 'beam_advisory_comparison' not in r:
            ids, base = contexts[r['family']]
            try:
                r['beam_advisory_comparison'] = beam_advisory(args.exe, base, ids, r['design'], compute=args.compute, deadline=time.monotonic() + 120)
            except LabError as err:
                r['beam_advisory_comparison'] = {"error": str(err)}
    records = result['candidates']
    families = {}
    for key in P.FAMILIES:
        mine = [r for r in records if r['family'] == key]
        cert = [r for r in mine if r.get('certification')]
        verified = [r for r in cert if r['certification']['verified']]
        reasons = Counter()
        for r in mine:
            if r.get('stage') == 'rejected at F2':
                reasons['F2:' + r['promotion']['reasons'][0]['quantity']] += 1
            c = r.get('certification')
            if c and not c['verified']:
                for name, gate in c['gates'].items():
                    if gate['status'] not in ('PASS', 'NOT_REQUIRED'):
                        reasons[f"{gate['status']}:{name}"] += 1
        mass = (lambda r: r['beam']['mass_kg'])        # CAD mass of the design (the shell counts the junction overlap of an I section twice)
        families[key] = dict(evaluated=len(mine), rejected_at_screening=sum(r.get('stage') == 'rejected at F2' for r in mine),
                             promoted=sum(r.get('promotion', {}).get('decision') in (screening.LIKELY, screening.UNCERTAIN) for r in mine),
                             certification_attempts=len(cert), verified=len(verified),
                             infeasible=sum(r['certification']['outcome'] == 'INFEASIBLE' for r in cert),
                             unverified=sum(r['certification']['outcome'] == 'UNVERIFIED' for r in cert),
                             solver_failures=sum(r['outcome'] == 'SOLVER_FAILED' or r.get('evaluation_failure') == 'SOLVER_FAILED' for r in mine),
                             timeouts=sum(r['outcome'] == 'TIMEOUT' or r.get('evaluation_failure') == 'TIMEOUT' for r in mine),
                             dominant_rejection_reason=reasons.most_common(1)[0] if reasons else None, rejection_reasons=dict(reasons),
                             certification_seconds=({'median': sorted(r['certification_seconds'] for r in cert)[len(cert) // 2], 'max': max(r['certification_seconds'] for r in cert),
                                                     'min': min(r['certification_seconds'] for r in cert)} if cert else None),
                             lightest_verified_mass_kg=min((mass(r) for r in verified), default=None),
                             lightest_verified_label=min(verified, key=mass)['label'] if verified else None)
    result.update(wall_seconds=time.monotonic() - start, evaluated=len(records), families=families,
                  certified=sum(f['verified'] for f in families.values()), certification_attempts=sum(f['certification_attempts'] for f in families.values()),
                  audit=screening.audit(records), best_certified_mass_kg_by_family={k: v['lightest_verified_mass_kg'] for k, v in families.items()})
    result['candidates_per_minute'] = len(records) * 60 / result['wall_seconds']
    save()
    print(json.dumps({k: v for k, v in result.items() if k != 'candidates'}, indent=2, default=str))


if __name__ == '__main__':
    main()
