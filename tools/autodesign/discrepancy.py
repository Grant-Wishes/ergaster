"""Beam->shell / shell->T10 discrepancy used for RANKING only.

A correction here scales a cheap response so that the search orders candidates better. It is guidance with
explicit uncertainty, never a certificate: ``certification.certify`` does not read it. It is disabled when the
calibration samples disagree (unstable) or when a design lies outside the calibrated design range.
"""
import statistics

MIN_SAMPLES = 4
MAX_SPREAD = 0.5          # (max - min) / median of the calibration ratios
RANGE_MARGIN = 0.10       # tolerated extrapolation beyond the calibrated range, as a fraction of that range


def quantile(values, q):
    ordered = sorted(values)
    position = q * (len(ordered) - 1)
    low = int(position)
    high = min(low + 1, len(ordered) - 1)
    return ordered[low] + (ordered[high] - ordered[low]) * (position - low)


def calibrate(designs, ratios):
    """Correction record from per-design ratios (fine / cheap), or an explicitly disabled one.

    ``designs`` are decision vectors (lists); ``ratios`` maps a quantity name to one ratio per design."""
    correction = {"guidance_only": True, "stable": True, "reason": "", "uncertainty": {}}
    if len(designs) < MIN_SAMPLES:
        return {**correction, "stable": False, "reason": f"fewer than {MIN_SAMPLES} calibration designs"}
    for name, values in ratios.items():
        if len(values) < MIN_SAMPLES:
            return {**correction, "stable": False, "reason": f"fewer than {MIN_SAMPLES} samples of {name}"}
        median = statistics.median(values)
        spread = (max(values) - min(values)) / median if median else float("inf")
        correction["uncertainty"][name] = spread
        if not spread <= MAX_SPREAD:
            return {**correction, "stable": False, "reason": f"{name} ratio spread {spread:.2f} exceeds {MAX_SPREAD}"}
        correction[name] = max(1.0, quantile(values, 0.9))
    columns = list(zip(*designs))
    correction["bounds"] = [(min(c), max(c)) for c in columns]
    return correction


def applies(correction, x=None):
    """(True, '') when the correction may rank this design, else (False, reason)."""
    if not correction:
        return False, "no correction"
    if not correction.get("stable", True):
        return False, correction.get("reason", "unstable calibration")
    bounds = correction.get("bounds")
    if x is not None and bounds:
        for value, (low, high) in zip(x, bounds):
            margin = RANGE_MARGIN * (high - low)
            if value < low - margin or value > high + margin:
                return False, "design outside the calibrated range"
    return True, ""
