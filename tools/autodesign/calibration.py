"""Split-conformal error bands for the Shell F2 screening level (Phase 20). Standard library only.

F2 is a coarse shell. For a set of calibration designs we know its relative error against the finest static shell level used by the
certification ladder (2.5 mm) and the sign of that error. Two one-sided quantities are kept per family and quantity:

  pessimism  how much F2 can be WORSE than the reference (F2 displacement above it, F2 frequency below it, F2 stress above it);
             rejecting an F2 violation must be shifted by this much, otherwise a design that the refined model passes could be lost
  optimism   how much F2 can be BETTER than the reference; a design that only just passes at F2 may fail refined by this much. Like the pessimism it is the larger of the
             conformal quantile and the largest value observed (Phase 21)

For n calibration points the conformal quantile is the ceil((n + 1)(1 - alpha))-th smallest value: under exchangeability the next
design's error does not exceed it with probability at least 1 - alpha. With fewer than ceil((1 - alpha) / alpha) points there is no finite
guarantee and the band is None (no rejection is then allowed). The calibration set is a fixed-seed Latin hypercube plus the corners of the
design box; the optimiser drifts toward thin walls and constraint boundaries, so an online audit (campaign.audit) checks every promoted pair.
"""
import math


def conformal_quantile(values, alpha=0.1):
    n = len(values)
    k = math.ceil((n + 1) * (1 - alpha))
    if k > n:
        return None
    return sorted(values)[k - 1]


def one_sided(errors, alpha=0.1):
    """errors: signed relative errors (F2 - reference) / reference, positive = F2 higher.
    Returns the bands of 'F2 higher than reference' and 'F2 lower than reference' (>= 0 each) and the sample size."""
    higher = [max(0.0, e) for e in errors]
    lower = [max(0.0, -e) for e in errors]
    return {"n": len(errors), "alpha": alpha,
            "order_statistic": math.ceil((len(errors) + 1) * (1 - alpha)),
            "higher": conformal_quantile(higher, alpha), "lower": conformal_quantile(lower, alpha),
            "mean": sum(errors) / len(errors) if errors else None, "min": min(errors, default=None), "max": max(errors, default=None)}


# Direction of "worse" for each screened quantity: displacement and stress are limited from above (F2 higher = worse),
# frequency from below (F2 lower = worse).
WORSE = {"disp_v": "higher", "disp_l": "higher", "stress_v": "higher", "stress_l": "higher", "f1": "lower"}


def bands(errors_by_quantity, alpha=0.1):
    """{quantity: {n, pessimism, optimism, ...}}; None where the sample is too small for a finite guarantee."""
    out = {}
    for quantity, errors in errors_by_quantity.items():
        stats = one_sided(errors, alpha)
        worse = WORSE.get(quantity, "higher")
        better = "lower" if worse == "higher" else "higher"
        # Rejecting a design that the refined model would pass is the costly mistake: the pessimism used to shift a rejection is the larger of the conformal quantile
        # (the finite-sample guarantee) and the largest pessimism actually observed (what the calibration set did show).
        observed = max((max(0.0, e if worse == "higher" else -e) for e in errors), default=0.0)
        pessimism = None if stats[worse] is None else max(stats[worse], observed)
        # The optimism (how much better than the reference F2 can be) decides whether a pass is 'likely' to be confirmed: the bias there is toward caution, so it takes the same rule
        # (Phase 21: on optimiser-like designs, which sit in the tail of the error distribution, the 90th-percentile quantile alone under-covers it).
        observed_better = max((max(0.0, -e if worse == "higher" else e) for e in errors), default=0.0)
        optimism = None if stats[better] is None else max(stats[better], observed_better)
        out[quantity] = {**stats, "pessimism": pessimism, "optimism": optimism, "worse_direction": worse, "observed_pessimism_max": observed, "observed_optimism_max": observed_better}
    return out


def audit(errors, band, alpha=0.1):
    """Empirical coverage of a band on held-out errors: fraction within the one-sided band, per direction."""
    if band is None or not errors:
        return None
    return sum(1 for e in errors if e <= (band.get("higher") or 0.0) + 1e-15 and -e <= (band.get("lower") or 0.0) + 1e-15) / len(errors)
