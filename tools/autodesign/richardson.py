"""Discretization bounds for series on a NON-UNIFORM refinement ladder (Phase 23G). Standard library only.

WHY. Phases 21-23E bounded a series by its raw increments (twice the last change, a geometric tail in the raw ratio, a trend on the raw differences). That is valid for a
constant refinement ratio of two. The local ladder (2, 3, 4, 6 layers across the wall) has ratios 1.5, 1.33, 1.5: a first-order series has raw ratio 1.0 and was refused a
bound (238 lines of the 23F audit), and with a low observed order (p = 0.5 - 0.7, typical next to an edge singularity) twice the last change UNDER-estimates the error of the
finest level (f = f0 + C h^0.65, layers 4 -> 6: 2 Delta = 0.19 C, true error 0.31 C). This module replaces every raw-increment rule on the local (SCL) path. The global gates
use ratio two (``evidence.run_study(ratio=2)``) and keep ``certification.conservative``.

PROCEDURE (Celik et al. 2008, Journal of Fluids Engineering 130, 078001, with the sign kept). Levels run coarse -> fine, h_k is the characteristic size of level k.
For a triplet (c, m, f) of consecutive levels:

    d1 = f_m - f_c,  d2 = f_f - f_m                       (increments, in the direction of the refinement)
    d2 / d1 = (h_f^p - h_m^p) / (h_m^p - h_c^p)           the signed observed order p (bisection)
    GCI of the finest level of the triplet  = Fs |d2| / (r^p_used - 1),   r = h_m / h_f,   Fs = 1.25

THE LITERAL RULE IS NOT SUFFICIENT (found in the Phase 23G review and by the synthetic suite). With p_used = min(p_obs, p_formal) the band is exact for a pure power law and
under-estimates the error as soon as a higher-order term is comparable: f = f0 + h^0.3 + h^1.3 on the ladder 2, 3, 4, 6 has p_obs = 1.05 / 0.98 on the two triplets (coherent
under any tolerance) and a band of 0.667 against a true error of 0.959; over a range of h of 3, h^0.3 + h^1.3 cannot be told from h^1. Since the observed order of three or four
values cannot certify the order of the tail, **the observed order is used only to ADMIT a series, and the band is computed at the order floor** (P_MIN = 0.3, the order below
which a series is declared non asymptotic):

    band = Fs |d2| / (r^P_MIN - 1)   >=   the literal band for every p_obs >= P_MIN       (more conservative, never less)

For e = C h^p (1 + a h) with p >= P_MIN and a of the sign of C, e_m / e_f >= r^P_MIN, so |d2|/(r^P_MIN - 1) >= |e_f| already without Fs: the same-sign case that defeats the
literal rule is covered. The opposite-sign case (a hump: the error passes through a stationary point) makes the fine triplet look fast; it is excluded by the asymmetric
coherence rule below.

ADMISSION (every condition in every noise corner and in every h coordinate; otherwise no bound, with the reason):
  1. at least four levels (the last four are used) with strictly decreasing sizes;
  2. all three increments have the same sign and none vanishes (a sign change is OSCILLATORY: a sign change proves a scatter of at least |d|/2 and the data give no
     upper bound on the scatter, so nothing is extrapolated and nothing is banded: UNVERIFIED);
  3. P_MIN <= p_A, p_B <= P_MAX (= p_formal + 1) for the two triplets (1-2-3 and 2-3-4);
  4. p_B <= p_A + ORDER_DELTA (the fine triplet must not be faster than the coarse one: a faster fine triplet is the signature of a hump).
The band is the larger of the two triplets' bands (band_A bounds the error of level 3; it bounds the error of level 4 because the increments all have one sign), then the
larger over the noise corners and over the h coordinates. A bound needs a band of at most 25 % of the value (BAND_LIMIT).

NOISE. Every value is moved by +- ETA |f| at all 2^4 corners; the corner with the largest band decides and a corner that loses admission refuses the bound.

h COORDINATES. The series carries the nominal size t / layers (the similarity coordinate of the family of meshes) and the measured local size of the line (the size the user asked
for). Both must admit the series; the band is the larger; ``governing`` names the coordinate. A measured size that is not strictly decreasing gives no bound (no fallback to the
friendlier coordinate).

ASSUMPTIONS written into every bound: f_k = f0 + C h_k^p (1 + O(h)) with p >= 0.3 monotone in the direction of the refinement; relative noise of the values at most ETA;
the series has no sign change of its increments; no scatter from the non-nestedness of the meshes (a series with such scatter shows sign changes and is refused).
"""
import math

P_MIN = 0.3             # below this order a series is treated as non asymptotic; the band is computed at this order
P_FORMAL = 2.0          # T10 displacement is third order, its stress (a first derivative) second order
P_MAX = P_FORMAL + 1.0  # an observed order above this is not admitted (numerical coincidence or a hump)
ORDER_DELTA = 0.5       # the fine triplet may not be faster than the coarse one by more than this
FS = 1.25               # safety factor of the GCI for three or more grids (Celik et al. 2008)
ETA = 3e-4              # assumed relative noise of a value (measured solver noise 8e-7; the synthetic suite is tested with up to 1e-4 and extra at 1e-3 and 1e-2)
BAND_LIMIT = 0.25
LEVELS_USED = 4
ASSUMPTIONS = ("f_k = f0 + C h_k^p (1 + O(h)), p >= 0.3, the increments have one sign", "relative noise of a value <= %.0e" % ETA,
               "h_k strictly decreasing in every coordinate (nominal t/layers and the measured local size)")


def observed_order(f, h):
    """Signed observed order of a triplet (coarse, mid, fine): p with (f_f - f_m)/(f_m - f_c) = (h_f^p - h_m^p)/(h_m^p - h_c^p), or None when the increments have opposite
    signs or one vanishes (no order exists) or the sizes are not strictly decreasing. A ratio of increments above the p -> -inf limit returns -20, below the p -> +inf limit +40."""
    fc, fm, ff = f
    hc, hm, hf = h
    d1, d2 = fm - fc, ff - fm
    if not (hc > hm > hf > 0) or d1 == 0.0 or d2 == 0.0 or (d1 > 0) != (d2 > 0):
        return None
    target = d2 / d1

    def g(p):                                               # decreasing from +inf (p -> -inf) to 0 (p -> +inf)
        if abs(p) < 1e-9:                                   # limit p -> 0: ln(h_f/h_m) / ln(h_m/h_c)
            return math.log(hf / hm) / math.log(hm / hc)
        return (hf ** p - hm ** p) / (hm ** p - hc ** p)
    lo, hi = -20.0, 40.0
    try:
        glo, ghi = g(lo), g(hi)
    except (OverflowError, ZeroDivisionError):
        return None
    if glo < target:
        return lo
    if ghi > target:
        return hi
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        try:
            gm = g(mid)
        except (OverflowError, ZeroDivisionError):
            return None
        if gm > target:
            lo = mid
        else:
            hi = mid
        if hi - lo < 1e-13:
            break
    return 0.5 * (lo + hi)


def _corners(values, eta):
    """The nominal values and the 2^n corners of the relative noise cube around them."""
    yield list(values)
    for mask in range(1 << len(values)):
        yield [v + (eta * abs(v) if (mask >> i) & 1 else -eta * abs(v)) for i, v in enumerate(values)]


def _admit(f, h):
    """(orders, why): the orders of the triplets (1-2-3, 2-3-4) of four values when the series is admitted, else (None, reason)."""
    inc = [f[i + 1] - f[i] for i in range(3)]
    if any(d == 0.0 for d in inc) or not (all(d > 0 for d in inc) or all(d < 0 for d in inc)):
        return None, "OSCILLATORY"
    pa, pb = observed_order(f[0:3], h[0:3]), observed_order(f[1:4], h[1:4])
    if pa is None or pb is None:
        return None, "OSCILLATORY"
    if not (P_MIN <= pa <= P_MAX) or not (P_MIN <= pb <= P_MAX):
        return None, "ORDER_OUT_OF_RANGE"
    if pb > pa + ORDER_DELTA:
        return None, "ORDERS_INCOHERENT"
    return (pa, pb), None


def _band(f, h, p):
    """Fs |d2| / (r^p - 1) for the triplets (1-2-3) and (2-3-4), the larger."""
    out = 0.0
    for i in (0, 1):
        r = h[i + 1] / h[i + 2]
        out = max(out, FS * abs(f[i + 2] - f[i + 1]) / (r ** p - 1.0))
    return out


def series_bound(values, *coordinates, eta=ETA):
    """The discretization band of the finest value of a series. ``coordinates``: one or more lists of sizes (coarse -> fine), one per h coordinate (the first is the nominal
    t / layers, the second the measured local size). Returns a dict: ``status`` BOUNDED / OSCILLATORY / ORDER_OUT_OF_RANGE / ORDERS_INCOHERENT / SIZES_INVALID /
    TOO_FEW_LEVELS / BAND_TOO_WIDE; ``band`` (absolute; None when there is no bound); ``band_literal`` (the band of the literal Celik rule p_used = min(p_obs, p_formal), for the
    record: never larger than ``band``); ``orders`` per coordinate; ``governing`` (the coordinate index whose band is the larger); ``fine``; ``assumptions``."""
    n = len(values)
    out = {"status": None, "band": None, "band_literal": None, "fine": values[-1] if values else None, "orders": [], "governing": None, "levels": n, "assumptions": ASSUMPTIONS}
    if n < LEVELS_USED:
        out["status"] = "TOO_FEW_LEVELS"
        return out
    f = [float(v) for v in values[-LEVELS_USED:]]
    if not all(math.isfinite(v) for v in f) or not coordinates:
        out["status"] = "SIZES_INVALID"
        return out
    bands, literal = [], []
    for k, sizes in enumerate(coordinates):
        if len(sizes) != n:
            out["status"] = "SIZES_INVALID"
            return out
        h = [float(s) for s in sizes[-LEVELS_USED:]]
        if not all(math.isfinite(s) and s > 0 for s in h) or any(h[i] <= h[i + 1] for i in range(LEVELS_USED - 1)):
            out["status"] = "SIZES_INVALID"
            return out
        band, lit, nominal = 0.0, 0.0, None
        for corner in _corners(f, eta):
            orders, why = _admit(corner, h)
            if why:
                out["status"] = why
                return out
            if nominal is None:
                nominal = orders
            band = max(band, _band(corner, h, P_MIN))
            lit = max(lit, _band_literal(corner, h, orders))
        out["orders"].append(nominal)
        bands.append(band)
        literal.append(lit)
    band = max(bands)
    out["governing"] = bands.index(band)
    out["band_literal"] = max(literal)
    if out["fine"] != 0 and band > BAND_LIMIT * abs(out["fine"]):
        out["status"], out["band_computed"] = "BAND_TOO_WIDE", band
        return out
    out["status"], out["band"] = "BOUNDED", band
    return out


def _band_literal(f, h, orders):
    """The literal Celik band, per triplet with its own p_used = min(p_obs, p_formal), the larger of the two."""
    out = 0.0
    for i in (0, 1):
        r = h[i + 1] / h[i + 2]
        out = max(out, FS * abs(f[i + 2] - f[i + 1]) / (r ** min(orders[i], P_FORMAL) - 1.0))
    return out
