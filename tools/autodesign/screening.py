"""Promotion policy of the family fidelity ladder (Phase 20).

BOX       the beam screens (validated strong predictor): a beam violation by more than the Phase 19 margins is not a rejection either;
          the beam only orders the candidates. The shell chain decides.
I, C      the shell F2 working mesh (family policy: element size follows the section) screens. The beam is advisory.

F2 is a stiffer shell than the refined ladder: its displacement and stress are LOWER and its frequency HIGHER than the finest level
(calibrate_f2.py measures the sign and size on a fixed design set). Therefore:

  REJECT_F2          the F2 value violates a limit even after it is moved by the calibrated pessimism of F2 (how much F2 can be WORSE than the
                     reference, split-conformal, alpha = 0.1). With no finite calibration for a quantity no rejection is allowed on it.
  PROMOTE_LIKELY     every screened quantity meets its limit even after the calibrated optimism of F2 (how much F2 can be BETTER than the
                     reference) is applied against it: a refined solve is expected to confirm.
  PROMOTE_UNCERTAIN  neither: F2 passes but the refined result may fail. It is promoted when the budget allows, ranked by mass within its class.

F2 never certifies anything. The buckling factor of F2 is recorded and used only to flag candidates close to the 1.5 requirement: ten-millimetre
class elements put three to six elements across a local plate, and the coarse level is not the same mode (Phase 19). Model validity (geometry
rules, an unresolved or failed solve) is checked before any limit. Every promoted candidate is audited later against the band (campaign audit).
"""
import json
import math
from pathlib import Path

import calibration
import policy as POL
import problem as P

OUT_OF_RANGE, REJECTION_DISABLED = "SCREENING_OUT_OF_CALIBRATION_RANGE", "F2_REJECTION_DISABLED_BY_AUDIT"

PHASE20_CALIBRATION = Path(__file__).resolve().parents[2] / "docs" / "evidence" / "phase20-f2-calibration.json"
CALIBRATION = Path(__file__).resolve().parents[2] / "docs" / "evidence" / "phase21-f2-calibration.json"      # the frozen bands (freeze_calibration.py); Phase 20 layout also accepted
REJECT, LIKELY, UNCERTAIN = "REJECT_F2", "PROMOTE_LIKELY", "PROMOTE_UNCERTAIN"


def load_bands(path=CALIBRATION):
    """{family: {quantity: band}} from the calibration evidence; empty when the file is absent (then nothing can be rejected at F2)."""
    path = Path(path)
    if not path.exists():
        return {}
    data = json.loads(path.read_text())
    return {key: (value.get("bands") or value["summary"]["bands"]) for key, value in data.get("families", {}).items()}


def load_calibration(path=CALIBRATION):
    """{family: {bands, domain}} of a calibration evidence file (Phase 20 layout, or the frozen Phase 21 layout with explicit ``bands`` and ``domain``).
    The supported range of a Phase 20 file is the bounding box of its calibration designs. Empty when the file is absent: nothing can then be rejected."""
    path = Path(path)
    if not path.exists():
        return {}
    data = json.loads(path.read_text())
    out = {}
    for key, fam in data.get("families", {}).items():
        bands = fam.get("bands") or fam["summary"]["bands"]
        domain = fam.get("domain") or domain_of(key, [row["design"] for row in fam.get("rows", [])]) or None
        out[key] = {"bands": bands, "domain": domain}
    return out


def violation(metrics, family_key, design, limits, bands, domain=None):
    """Total relative excess over the screened limits, each quantity moved by the calibrated pessimism of F2 (what F2 can overstate) inside the supported
    range, raw outside it or without a band. Zero exactly when ``screen`` finds nothing to reject: the search constraint of the optimiser."""
    inside = not out_of_range(family_key, design, domain)
    total = 0.0
    for name, value, limit, upper in screened_quantities(metrics, family_key, design, limits):
        band = (bands or {}).get(name)
        moved = shifted(value, band, upper, worse=True) if (inside and band) else None
        moved = value if moved is None else moved
        total += max(0.0, ((moved - limit) if upper else (limit - moved)) / limit)
    return total


def nominal_shear(family_key, design, lateral):
    import certification
    return certification.nominal_shear(family_key, design, lateral)


def screened_quantities(metrics, family_key, design, limits):
    """(name, value, limit, upper) for each screened quantity. Stress is the nominal support stress combined with the nominal shear."""
    out = []
    out.append(("disp_v", abs(metrics["disp_z_m"]), limits["delta_max"], True))
    for key, lateral in (("stress_v", False), ("stress_l", True)):
        axial = metrics["nominal_stress_y_Pa" if lateral else "nominal_stress_z_Pa"]
        tau = nominal_shear(family_key, design, lateral)
        out.append((key, math.sqrt(axial ** 2 + 3 * tau ** 2), limits["sigma_allow"], True))
    out.append(("f1", metrics["f1_modal_Hz"], limits["f_min"], False))
    return out


def shifted(value, band, upper, worse):
    """Value moved by the calibrated error band. worse=True: toward what F2 can be pessimistic about (used to reject);
    worse=False: against the limit by the optimism of F2 (used for the likely-feasible class). None when the band does not exist."""
    key = "pessimism" if worse else "optimism"
    amount = band.get(key) if band else None
    if amount is None:
        return None
    # F2 higher than the reference is the pessimistic direction for upper-limited quantities (the reference would be lower).
    if upper:
        return value * (1 - amount) if worse else value * (1 + amount)
    return value * (1 + amount) if worse else value * (1 - amount)


def features(family_key, design):
    """The quantities the supported range of the F2 bands is stated on: the design parameters and the derived quantities the F2 error depends on
    (wall slenderness per plate, F2 element size against the thinnest wall, thinnest wall)."""
    width = design.get("W", design.get("bf"))
    size = POL.f2_size_m(POL.policy_for(family_key), design) * 1e3
    tmin = min(design["tw"], design["tf"])
    flange = (width - design["tw"]) / (2 * design["tf"] if family_key == "ibeam" else design["tf"])
    out = {name: design[name] for name in sorted(design)}
    out.update(f2_size_mm=size, size_over_tmin=size / tmin, web_slenderness=(design["H"] - 2 * design["tf"]) / design["tw"], flange_slenderness=flange, t_min=tmin)
    return out


def domain_of(family_key, designs, margin=0.0):
    """Supported range: the bounding box (not the convex hull: in four dimensions with a few dozen points the hull is far too thin) of every feature over
    the designs the bands were fitted or validated on."""
    boxes = {}
    for design in designs:
        for name, value in features(family_key, design).items():
            lo, hi = boxes.get(name, (value, value))
            boxes[name] = (min(lo, value), max(hi, value))
    return {name: [lo - margin * abs(lo), hi + margin * abs(hi)] for name, (lo, hi) in boxes.items()}


def out_of_range(family_key, design, domain, tolerance=1e-9):
    """Features of ``design`` outside the supported range: [(feature, value, lo, hi)]. Empty when inside or when no domain is declared for the family."""
    if not domain:
        return []
    out = []
    for name, value in features(family_key, design).items():
        if name not in domain:
            continue
        lo, hi = domain[name]
        if value < lo - tolerance * max(1.0, abs(lo)) or value > hi + tolerance * max(1.0, abs(hi)):
            out.append((name, value, lo, hi))
    return out


class GuardBand:
    """Online audit of the F2 bands during a campaign, with a rule declared BEFORE the campaign.

    Two kinds of evidence, both a count of misses among m checks against the nominal rate ``alpha`` of the one-sided conformal bands:
      promoted    a promoted candidate that was certified: was the F2-versus-refined error on the PESSIMISM side inside the band? (a miss makes
                  the rejection of similar candidates unsafe)
      rejected    a sample of F2-rejected candidates re-evaluated at the reference: a FALSE REJECTION is a rejected candidate whose violated quantity
                  is within its limit at the reference.
    The audit of promoted candidates alone is blind to wrong rejections (promotion is selected by the band), hence the second kind.
    Rule: after at least ``min_checks`` checks, an exact binomial tail P(X >= misses | n, alpha) below ``level`` trips the guard: F2 REJECTIONS ARE
    DISABLED (every candidate is promoted, ordered by mass) and the event is recorded. The guard never changes a band."""

    def __init__(self, alpha=0.1, level=0.05, min_checks=10):
        self.alpha, self.level, self.min_checks = alpha, level, min_checks
        self.counts = {"promoted": [0, 0], "rejected": [0, 0]}        # [checks, misses]
        self.events = []

    @staticmethod
    def tail(n, misses, p):
        return sum(math.comb(n, k) * p ** k * (1 - p) ** (n - k) for k in range(misses, n + 1))

    def add(self, kind, miss, note=None):
        slot = self.counts[kind]
        slot[0] += 1
        slot[1] += int(bool(miss))
        if miss:
            self.events.append({"kind": kind, "note": note})

    def status(self):
        out = {}
        for kind, (n, misses) in self.counts.items():
            tail = self.tail(n, misses, self.alpha) if n else 1.0
            out[kind] = {"checks": n, "misses": misses, "binomial_tail": tail, "tripped": n >= self.min_checks and tail < self.level}
        return out

    def rejection_enabled(self):
        return not any(v["tripped"] for v in self.status().values())

    def to_dict(self):
        return {"alpha": self.alpha, "level": self.level, "min_checks": self.min_checks, "status": self.status(), "rejection_enabled": self.rejection_enabled(),
                "events": self.events}


def screen(metrics, family_key, design, limits, bands, buckling_f2=None, buckling_required=P.BUCKLING_FACTOR_MIN, domain=None, guard=None):
    """Decision of the F2 screening for one candidate; ``bands`` is load_bands()[family]."""
    policy = POL.policy_for(family_key)
    reasons, margins, calibrated = [], {}, True
    likely = True
    for name, value, limit, upper in screened_quantities(metrics, family_key, design, limits):
        band = (bands or {}).get(name)
        margins[name] = ((limit - value) if upper else (value - limit)) / limit
        low = shifted(value, band, upper, worse=True)
        if low is None:
            calibrated = False
        elif (low > limit) if upper else (low < limit):
            reasons.append({"quantity": name, "f2_value": value, "limit": limit, "after_calibrated_pessimism": low,
                            "why": "violates the limit even if F2 were as pessimistic as calibrated"})
        high = shifted(value, band, upper, worse=False)
        if high is None or ((high > limit) if upper else (high < limit)):
            likely = False
    flags = []
    if buckling_f2 is not None:
        margins["buckling_f2_over_required"] = buckling_f2 / buckling_required
        if buckling_f2 < 3 * buckling_required:
            flags.append("BUCKLING_NEAR_REQUIREMENT")      # F2 buckling is coarse: close to the requirement means uncertain, not failed
    outside = out_of_range(family_key, design, domain)
    if outside:
        # Outside the range the bands were fitted and validated on, no statement about F2 is supported: nothing may be rejected and nothing is 'likely'.
        flags.append(OUT_OF_RANGE)
        calibrated = False
        reasons_found, reasons = reasons, []
    else:
        reasons_found = []
    if guard is not None and not guard.rejection_enabled() and reasons:
        flags.append(REJECTION_DISABLED)
        reasons_found, reasons = reasons, []
    if reasons:
        decision = REJECT
    else:
        decision = LIKELY if likely and calibrated else UNCERTAIN
    out = {"decision": decision, "role": policy.beam_role, "reasons": reasons, "margins": margins, "calibrated": calibrated, "flags": flags}
    if outside:
        out["out_of_range"] = [{"feature": n, "value": v, "supported": [lo, hi]} for n, v, lo, hi in outside]
    if reasons_found:
        out["withheld_rejection"] = reasons_found            # what the rejection would have been: kept for the audit
    return out


def audit(promoted):
    """Online audit of the bands: promoted candidates that were later certified give a pair (F2, refined) for each screened quantity.
    Returns {quantity: {n, outside}}: the number of pairs whose F2-versus-refined error fell outside the calibrated one-sided band."""
    out = {}
    for item in promoted:
        for name, entry in item.get("audit_pairs", {}).items():
            slot = out.setdefault(name, {"n": 0, "outside": 0})
            slot["n"] += 1
            slot["outside"] += int(not entry["inside_band"])
    return out
