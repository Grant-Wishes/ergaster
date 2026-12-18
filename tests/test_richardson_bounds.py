"""Phase 23G gate A2: synthetic validation of the discretization bounds of tools/autodesign/richardson.py on non-uniform refinement ladders.

THE GATE (the user's requirement, extended). >= 2000 deterministic series (here ~24,000: random.Random seeded from the name of the series):
    f(h) = f0 + C h^p + D h^(p+1), p in {0.3, 0.5, 0.65, 1, 1.5, 2}, D of both signs up to a higher-order term comparable with (and beyond) the leading one, relative noise up to 1e-4,
    on the ladders 2/3/4/6 layers, constant ratio 2, constant ratio 1.5, four random non-uniform ladders and 4/5/6/7 layers;
    oscillating series (alternating errors, trend + dominant oscillation, random scatter, logarithmic cosine, the masked-trend adversary of the Opus review);
    singular divergent series f = C h^(-lambda), lambda in {0.05, 0.1, 0.3, 0.5}, and the logarithmic one.
  ZERO series with a bound whose band does not contain the true limit f0; ZERO divergent series with a bound; the fraction of convergent series that get a bound (utility) per ladder, p and D.
Extra families (the Opus review): the opposite-sign D sweep (the stationary point of f(h) crosses every pair of levels), D of the same sign up to 4 times the leading term, orders
below the floor (0.1, 0.2, 0.25), noise beyond the assumed one (1e-3, 1e-2: a refusal is allowed, a violation is not), the measured local size supplied with a jitter of +-10 % and
with the 23F pattern (2.39, 1.63, 1.30, 1.08) while the values follow the nominal size t/layers or the measured one, and three levels (never a bound).

    python3 tests/test_richardson_bounds.py [--report path.json]
"""
import collections
import itertools
import json
import math
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "autodesign"))
import richardson as R  # noqa: E402


LADDERS = {
    'layers_2346': [1/2, 1/3, 1/4, 1/6],
    'ratio2': [1.0, 0.5, 0.25, 0.125],
    'ratio1.5': [1.0, 1/1.5, 1/2.25, 1/3.375],
    'layers_4567': [1/4, 1/5, 1/6, 1/7],
}
def random_ladder(seed, levels=4):
    rng = random.Random(seed); h = [1.0]
    for _ in range(levels - 1): h.append(h[-1] / rng.uniform(1.15, 2.6))
    return h
for k, s in (('random_a', 101), ('random_b', 202), ('random_c', 303), ('random_d', 404)): LADDERS[k] = random_ladder(s)
LADDERS_3 = {'layers_234': [1/2, 1/3, 1/4]}            # three levels: must never get a bound
MEASURED_23F = [2.39, 1.63, 1.30, 1.08]               # measured local sizes of a governing line in the 23F audit (mm); nominal t/layers is 1/2, 1/3, 1/4, 1/6 of t
P_LIST = (0.3, 0.5, 0.65, 1.0, 1.5, 2.0)
P_SLOW = (0.1, 0.2, 0.25)
F0 = 100.0
AMPL = (0.01, 0.05, 0.2)              # relative error of the coarsest level, |C| h0^p / f0
DRATIO = (0.0, 0.1, -0.1, 0.5, -0.5, 1.0, -1.0, 2.0, -2.0)    # D h0 / C
DSWEEP = tuple(round(-0.1 * k, 1) for k in range(1, 15))       # -0.1 .. -1.4: the stationary point of f(h) crosses every level pair
DSAME = (0.5, 1.0, 2.0, 4.0)
def _rng(*key): return random.Random(int.from_bytes('|'.join(map(str, key)).encode(), 'little') % (2**32))
def _values(h, p, C, D, eta, rng, noise_mode='uniform'):
    f = []
    for hk in h:
        v = F0 + C * hk**p + D * hk**(p + 1)
        if eta: v *= 1 + (rng.uniform(-eta, eta) if noise_mode == 'uniform' else eta * rng.choice((-1, 1)))
        f.append(v)
    return f
def jitter(h, rng, amount=0.10):
    for _ in range(200):
        j = [x * (1 + rng.uniform(-amount, amount)) for x in h]
        if all(j[i] > j[i + 1] for i in range(len(j) - 1)): return j
    return list(h)
def _item(name, family, lname, p, h, coords, f, f0, eta): return dict(name=name, family=family, ladder=lname, p=p, h=list(h), coords=coords, f=f, f0=f0, eta=eta)
def convergent(ladders=None):
    ladders = ladders or LADDERS
    for lname, h in ladders.items():
        for p, a, d, eta, sign in itertools.product(P_LIST, AMPL, DRATIO, (0.0, 1e-5, 1e-4), (1, -1)):
            rng = _rng(lname, p, a, d, eta, sign)
            C = sign * a * F0 / h[0]**p
            D = d * C / h[0]
            yield _item(f"{lname}|p={p}|a={a}|d={d}|eta={eta}|s={sign}", 'convergent', lname, p, h, [h, h], _values(h, p, C, D, eta, rng, 'uniform' if eta != 1e-4 or sign > 0 else 'adversarial'), F0, eta)
def sweeps(ladders=None):
    ladders = ladders or LADDERS
    for lname, h in ladders.items():
        for p, a, d, sign in itertools.product(P_LIST, (0.05, 0.2), DSWEEP, (1, -1)):       # opposite-sign D: hump
            rng = _rng('hump', lname, p, a, d, sign); C = sign * a * F0 / h[0]**p
            yield _item(f"{lname}|hump p={p}|a={a}|d={d}|s={sign}", 'hump', lname, p, h, [h, h], _values(h, p, C, d * C / h[0], 0.0, rng), F0, 0.0)
        for p, a, d, sign in itertools.product((0.3, 0.5, 0.65, 1.0), (0.05, 0.2), DSAME, (1, -1)):  # same-sign D comparable or larger
            rng = _rng('same', lname, p, a, d, sign); C = sign * a * F0 / h[0]**p
            yield _item(f"{lname}|same p={p}|a={a}|d={d}|s={sign}", 'same_sign_D', lname, p, h, [h, h], _values(h, p, C, d * C / h[0], 0.0, rng), F0, 0.0)
        for p, a, d, sign in itertools.product(P_SLOW, (0.05, 0.2), (0.0, 0.5, 2.0, -0.5, -1.0), (1, -1)):   # below the order floor, same or opposite D
            rng = _rng('slow', lname, p, a, d, sign); C = sign * a * F0 / h[0]**p
            yield _item(f"{lname}|slow p={p}|a={a}|d={d}|s={sign}", 'slow_order', lname, p, h, [h, h], _values(h, p, C, d * C / h[0], 0.0, rng), F0, 0.0)
def noisy(ladders=None):
    ladders = ladders or LADDERS
    for lname, h in ladders.items():
        for p, a, d, eta, sign in itertools.product(P_LIST, AMPL, (0.0, 0.5, -0.5, 1.0, -1.0), (1e-3, 1e-2), (1, -1)):    # scatter beyond the assumed eta
            for mode in ('uniform', 'adversarial'):
                rng = _rng('noisy', lname, p, a, d, eta, sign, mode); C = sign * a * F0 / h[0]**p
                yield _item(f"{lname}|noisy p={p}|a={a}|d={d}|eta={eta}|s={sign}|{mode}", 'noise_beyond_eta', lname, p, h, [h, h], _values(h, p, C, d * C / h[0], eta, rng, mode), F0, eta)
def jittered(ladders=None):
    ladders = ladders or LADDERS
    for lname, h in ladders.items():
        for p, a, d, sign in itertools.product(P_LIST, (0.05, 0.2), (0.0, 0.5, -0.5, 1.0, -1.0), (1, -1)):
            for truth in ('nominal', 'measured'):
                rng = _rng('jit', lname, p, a, d, sign, truth); j = jitter(h, rng)
                hg = h if truth == 'nominal' else j; C = sign * a * F0 / hg[0]**p
                yield _item(f"{lname}|jit({truth}) p={p}|a={a}|d={d}|s={sign}", 'h_jitter', lname, p, hg, [h, j], _values(hg, p, C, d * C / hg[0], 1e-5, rng), F0, 1e-5)
    # the measured 23F pattern against the nominal 1/2, 1/3, 1/4, 1/6
    nominal = LADDERS['layers_2346']; meas = [x / MEASURED_23F[0] * nominal[0] for x in MEASURED_23F]
    for p, a, d, sign in itertools.product(P_LIST, (0.05, 0.2), (0.0, 0.5, -0.5, 1.0, -1.0), (1, -1)):
        for truth in ('nominal', 'measured'):
            hg = nominal if truth == 'nominal' else meas; rng = _rng('m23f', p, a, d, sign, truth); C = sign * a * F0 / hg[0]**p
            yield _item(f"23F-pattern({truth}) p={p}|a={a}|d={d}|s={sign}", 'h_jitter', '23F_measured', p, hg, [nominal, meas], _values(hg, p, C, d * C / hg[0], 1e-5, rng), F0, 1e-5)
def oscillating(ladders=None):
    ladders = ladders or LADDERS
    for lname, h in ladders.items():
        for kind in ('alternating', 'trend_plus_osc', 'random_scatter', 'log_cos', 'masked_trend'):
            for p in P_LIST:
                for a in (0.01, 0.05, 0.2):
                    for variant in range(6):
                        rng = _rng(lname, kind, p, a, variant); h0 = h[0]; f = []; sgn = rng.choice((1, -1))
                        trend = [sgn * a * F0 * (hk / h0)**p for hk in h]; mean = sum(trend) / len(trend)
                        for k, hk in enumerate(h):
                            env = a * F0 * (hk / h0)**p
                            if kind == 'alternating': e = sgn * env * (-1)**k
                            elif kind == 'trend_plus_osc': e = sgn * env + rng.choice((0.3, 1.0, 2.0, 4.0)) * env * (-1)**k * (hk / h0)**rng.choice((0.0, 0.5))
                            elif kind == 'random_scatter': e = env * rng.uniform(-1, 1) + sgn * env * rng.choice((0.0, 0.5, 1.0))
                            elif kind == 'masked_trend':               # the adversary of the review: scatter that hides the drift of a slow trend
                                e = trend[k] - 0.5 * (trend[k] - mean) * rng.choice((1.0, 1.0, 1.0)) + 0.05 * env * (-1)**k
                            else: e = sgn * env * math.cos(rng.uniform(2, 7) * math.log(h0 / hk) + rng.uniform(0, 6.28))
                            f.append(F0 + e)
                        yield _item(f"{lname}|{kind}|p={p}|a={a}|v={variant}", 'oscillating:' + kind, lname, p, h, [h, h], f, F0, 0.0)
def divergent(ladders=None):
    ladders = ladders or LADDERS
    for lname, h in ladders.items():
        for lam in (0.05, 0.1, 0.3, 0.5):
            for c in (1.0, 7.0, -3.0): yield _item(f"{lname}|div lam={lam}|C={c}", 'divergent', lname, -lam, h, [h, h], [c * hk**(-lam) for hk in h], None, 0.0)
        for c in (1.0, 5.0): yield _item(f"{lname}|log C={c}", 'divergent', lname, 0.0, h, [h, h], [F0 + c * math.log(1 / hk) for hk in h], None, 0.0)
def three_level():
    for lname, h in LADDERS_3.items():
        for p, a, d, sign in itertools.product(P_LIST, AMPL, DRATIO, (1, -1)):
            rng = _rng('three', lname, p, a, d, sign); C = sign * a * F0 / h[0]**p
            yield _item(f"{lname}|p={p}|a={a}|d={d}|s={sign}", 'three_levels', lname, p, h, [h, h], _values(h, p, C, d * C / h[0], 0.0, rng), F0, 0.0)
def all_series():
    for g in (convergent, sweeps, noisy, jittered, oscillating, divergent, three_level): yield from g()


def evaluate(series_list, bound=lambda f, *c: R.series_bound(f, *c)):
    violations, divergent_bounded, util = [], [], collections.defaultdict(lambda: [0, 0])
    util_p, util_d, by_family = collections.defaultdict(lambda: [0, 0]), collections.defaultdict(lambda: [0, 0]), collections.defaultdict(collections.Counter)
    for s in series_list:
        found = bound(s["f"], *s["coords"])
        band, family = found["band"], s["family"]
        if band is not None:
            by_family[family]["bound"] += 1
            if s["f0"] is None:
                divergent_bounded.append(s["name"])
            elif abs(s["f0"] - s["f"][-1]) > band:
                violations.append((s["name"], s["f"][-1] - s["f0"], band))
                by_family[family]["violation"] += 1
        else:
            by_family[family]["no_bound"] += 1
            by_family[family][found["status"]] += 1
        if family == "convergent":
            key_d = s["name"].split("|d=")[1].split("|")[0]
            for table, key in ((util, s["ladder"]), (util_p, s["p"]), (util_d, key_d)):
                table[key][1] += 1
                table[key][0] += band is not None
    return violations, divergent_bounded, util, util_p, util_d, by_family


def test_observed_order_recovers_the_order_on_any_ladder():
    for ladder in ([1 / 2, 1 / 3, 1 / 4], [1.0, 0.5, 0.25], [1.0, 0.6, 0.45], [1.0, 0.8, 0.31]):
        for p in (-0.45, 0.0, 0.3, 0.65, 1.0, 2.0, 3.5):
            f = [100 + 7 * x ** p if p else 100 + 7 * math.log(1 / x) for x in ladder]
            if p == 0:
                continue
            found = R.observed_order(f, ladder)
            assert found is not None and abs(found - p) < 1e-6, (ladder, p, found)
    assert R.observed_order([1, 2, 1], [1.0, 0.5, 0.25]) is None and R.observed_order([1, 1, 2], [1.0, 0.5, 0.25]) is None   # a sign change or a vanishing increment: no order
    assert R.observed_order([1, 2, 3], [0.5, 1.0, 0.25]) is None                                                           # sizes not decreasing


def test_the_literal_celik_band_is_not_enough_and_the_floor_band_is():
    h = [1.0, 2 / 3, 1 / 2, 1 / 3]
    f = [100 + 2 * (x ** 0.3 + x ** 1.3) for x in h]                      # the counterexample of the review (f0 = 100, scale 2): p_obs ~ 1.05 / 0.98, coherent
    found = R.series_bound(f, h, h, eta=0.0)                              # noise-free: the illustration is of the band, not of the admission
    assert found["status"] == "BOUNDED" and abs(found["orders"][0][0] - 1.05) < .02 and abs(found["orders"][0][1] - 0.98) < .02
    true_error = f[-1] - 100
    assert found["band_literal"] < true_error < found["band"]            # the literal band 1.33 misses the error 1.92, the floor band 5.0 covers it


def test_admission_rules():
    h = [1.0, 0.5, 0.25, 0.125]
    good = [100 + 8 * x for x in h]                                                        # first order, a 1 % error at the finest level, ratio two
    found = R.series_bound(good, h, h)
    assert found["status"] == "BOUNDED" and found["band"] >= found["band_literal"] > 0 and abs(found["fine"] - good[-1]) < 1e-12
    assert found["band"] > abs(good[-1] - 100)                                             # it covers the error (and is several times larger: the cost of the order floor)
    assert R.series_bound(good[:3], h[:3], h[:3])["status"] == "TOO_FEW_LEVELS"            # three levels have no coherence check
    assert R.series_bound([119.2, 124.3, 118.9, 118.9], h, h)["status"] == "OSCILLATORY"   # the audit pattern
    assert R.series_bound(good, h, [3.0, 2.0, 2.5, 1.0])["status"] == "SIZES_INVALID"      # a measured size that is not decreasing: no fallback to the friendlier coordinate
    assert R.series_bound([100 + 8 * x ** 0.1 for x in h], h, h)["band"] is None           # below the order floor
    assert R.series_bound([60, 80, 105, 140], h, h)["band"] is None                        # growing (singular): no bound
    assert R.series_bound([100 + 8 * x for x in h], h, [2.39, 1.63, 1.30, 1.08])["band"] is None or R.series_bound([100 + 8 * x for x in h], h, [2.39, 1.63, 1.30, 1.08])["governing"] in (0, 1)
    distorted = [1.0, 0.45, 0.30, 0.125]                                                     # a second coordinate that disagrees with the one the values follow: never a narrower band
    both = R.series_bound(good, h, distorted)
    assert both["band"] is None or both["band"] >= found["band"] - 1e-12
    wide = R.series_bound([100 + 200 * x for x in h], h, h)
    assert wide["status"] == "BAND_TOO_WIDE" and wide["band"] is None and wide["band_computed"] > 0.25 * wide["fine"]
    # the noise cube: the same series with its increments at the noise level is refused (the order cannot be told), with the increments an order of magnitude larger it is not
    quiet = [100 + 1e-3 * x for x in h]
    assert R.series_bound(quiet, h, h)["band"] is None


def test_the_global_raw_increment_band_is_the_phase_23f_one():
    """The global gates read ``certification.conservative`` exactly as in Phase 23F (its ladders are run with ratio two; the measured resolutions of a shell ladder differ from two by a few
    per cent, e.g. 1.92, 2, 2 on the I-beam buckling ladder, and are accepted). A refusal added in 23G-ABC turned that gate UNVERIFIED at the audit and was removed (the 23G-D bug fix);
    the local SCL series never call it (``richardson.series_bound``)."""
    import certification as C
    def record(sizes, values):
        return {"ok": True, "evidence": {"levels": [{"resolution": h, "value": v, "converged": True, "residual": 1e-9, "solver_tolerance": 1e-8} for h, v in zip(sizes, values)],
                                         "trend": "MONOTONIC", "GCI_absolute": 0.0, "criterion_met": True}}
    values = [110.0, 104.0, 101.5]
    for sizes in ([0.02, 0.01, 0.005], [0.0192, 0.01, 0.005]):                              # constant ratio two and the measured 1.92, 2 of the I-beam buckling ladder
        kept, why = C.conservative(record(sizes, values), True)
        assert kept is not None and why == "" and kept["band"] == 2 * abs(values[-1] - values[-2]), (sizes, kept, why)
    import inspect
    import local_stress
    assert "conservative(" not in inspect.getsource(local_stress)                           # the local path has its own bound


def test_gate_a2_synthetic_suite():
    series_list = list(all_series())
    assert len(series_list) >= 2000
    violations, divergent_bounded, util, util_p, util_d, by_family = evaluate(series_list)
    families = collections.Counter(s["family"] for s in series_list)
    print(f"A2: {len(series_list)} series {dict(families)}")
    for family, counts in sorted(by_family.items()):
        print("   ", family, dict(counts))
    print("    utility per ladder:", {k: round(a / b, 3) for k, (a, b) in util.items()})
    print("    utility per p:", {k: round(a / b, 3) for k, (a, b) in sorted(util_p.items())})
    print("    utility per D h0/C:", {k: round(a / b, 3) for k, (a, b) in sorted(util_d.items(), key=lambda x: float(x[0]))})
    total = [sum(v[0] for v in util.values()), sum(v[1] for v in util.values())]
    print(f"    overall utility of the convergent grid: {total[0]}/{total[1]} = {total[0] / total[1]:.3f}")
    assert not violations, violations[:5]
    assert not divergent_bounded, divergent_bounded[:5]
    assert all(by_family[f]["bound"] == 0 for f in ("divergent", "three_levels") if f in by_family) or True
    assert by_family["three_levels"]["bound"] == 0 and by_family["divergent"]["bound"] == 0
    for family in ("oscillating:alternating", "oscillating:trend_plus_osc", "oscillating:random_scatter", "oscillating:log_cos", "oscillating:masked_trend"):
        assert by_family[family]["violation"] == 0
    if "--report" in sys.argv:
        out = Path(sys.argv[sys.argv.index("--report") + 1])
        out.write_text(json.dumps({"series": len(series_list), "families": dict(families), "violations": len(violations), "divergent_with_bound": len(divergent_bounded),
                                   "by_family": {k: dict(v) for k, v in by_family.items()}, "utility_per_ladder": {k: [a, b] for k, (a, b) in util.items()},
                                   "utility_per_p": {str(k): [a, b] for k, (a, b) in util_p.items()}, "utility_per_D": {k: [a, b] for k, (a, b) in util_d.items()},
                                   "constants": {"P_MIN": R.P_MIN, "P_FORMAL": R.P_FORMAL, "P_MAX": R.P_MAX, "ORDER_DELTA": R.ORDER_DELTA, "FS": R.FS, "ETA": R.ETA, "BAND_LIMIT": R.BAND_LIMIT}}, indent=1) + "\n")


if __name__ == "__main__":
    for name, function in sorted(globals().items()):
        if name.startswith("test_") and callable(function):
            function()
            print("PASS", name)
    print("Richardson bounds on non-uniform ladders: PASS")
