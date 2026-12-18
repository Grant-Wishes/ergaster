"""Time budget of the evidence studies (Phase 21). Standard library only.

Phase 20 gave every study of a certification the same hard timeout (three times the per-solve safety timeout). The expensive study is the tracked
buckling ladder (four shell levels, the finest 1.25-5 mm, and one re-solve of the finest level with more modes when the cluster window is not closed), and
its cost depends on the design by an order of magnitude. One number cannot serve a 30 s ladder and a 1000 s one. This module decides, BEFORE a study runs:

  tiers           (normal, maximum) seconds per family and study class (``TIERS``). ``normal`` is what a study that fits the model gets;
                  ``maximum`` is the most any single study may ever receive.
  cost model      ``predict_ladder``: shell DOFs of every level from the wall layout (validated against measured DOFs), PCG iterations per level and a cost per
                  DOF-iteration, frozen constants fitted on measured CUDA/CPU solves (``COST``; evidence docs/evidence/phase21-cost-model.json). The model is an
                  order-of-magnitude predictor: it states a central value and a [low, high] range; it is NOT used to certify or to reject a design.
  decision        RUN        high <= normal: the study gets ``normal``.
                  EXTENDED   high > normal and low <= maximum: the study gets min(maximum, 1.1 * high * speed), with the reason recorded. ``speed`` >= 1 is
                             the measured slowness of the EARLIER studies of the same candidate on this host (progress evidence); it can only lengthen the
                             grant, so the run/refuse classification below depends on frozen constants and the design alone.
                  REFUSED    low > maximum: even the optimistic cost exceeds the maximum. The study is not started; the gate is UNVERIFIED with
                             BUDGET_EXCEEDED_PREDICTED. Deterministic: same design and constants, same decision.
                  SKIPPED    a previous ladder of the same candidate ended with an unidentifiable cluster (CLUSTER_TRUNCATED, UNCERTAIN, ...): the candidate cannot be
                             certified whatever the next ladder says, so its remaining buckling study is not run (gate UNVERIFIED, NOT_RUN...). The only thing lost is a
                             possible certain FAIL of the other load case, which would not change the fate of the candidate.
                  DENIED     the pathology is correlated in a region of the design space, not in one candidate: after ``FAMILY_DENIAL_THRESHOLD`` candidates of a family ended
                             with an unidentifiable cluster, the remaining candidates of the family get ``normal`` and no extension (a cost decision, recorded).
  exhaustion      a study that reaches its grant ends TIMEOUT: CENSORED evidence, recorded with the grant (store.StudyCache re-runs it only for a larger one), never
                  physical infeasibility, never learned from. The record carries ``mispredicted`` when the model said it would fit.
Every decision, the observed time and the outcome are recorded per candidate (``Budget.records``) and end up in the certification record.
"""
import math
import statistics
import threading
from dataclasses import dataclass

import problem as P

COST = {
    "version": 1,
    "source": "docs/evidence/phase21-cost-model.json (CUDA ladders of channel lhs7, vertical and lateral, 10/5/2.5/1.25 mm; I-beam ladders of the Phase 21 integration run; "
              "Phase 20 buckling solves of the I and channel references, CPU and CUDA)",
    "seconds_per_dof_iteration": {"cuda": 1.25e-7, "cpu": 2.0e-7},
    "iterations_at_10mm": 4000.0,           # PCG iterations of one buckling solve at 10 mm (measured 2.9k - 12.2k: well conditioned ladders ~3-5k, the lhs7 lateral case 12k)
    "iteration_exponent": 0.77,             # iterations ~ (10 mm / h)^0.77: x1.7 per halving of h (measured x1.2 - x2.4)
    "dof_factor": 1.1,                      # shell DOFs = 6 * nodes; nodes = wall midline area / h^2 (validated: estimate / actual 0.73 - 0.97, median 0.92)
    "finest_mode_factor": 0.9,              # four modes at the finest level instead of six
    "resolve_factor": 1.25,                 # the cluster re-solve of the finest level (8 modes) costs this much of the finest level
    "range": (0.2, 2.0),                    # actual / central over the observed ladders (0.31 - 1.5) with margin
}


@dataclass(frozen=True)
class Tier:
    normal_s: float
    maximum_s: float


STATIC, MODAL, BUCKLING = "static", "modal", "buckling"
TIERS = {
    "box": {STATIC: Tier(600, 1200), MODAL: Tier(600, 1200), BUCKLING: Tier(900, 1800)},
    "ibeam": {STATIC: Tier(600, 1200), MODAL: Tier(600, 1200), BUCKLING: Tier(900, 1800)},
    "channel": {STATIC: Tier(600, 1200), MODAL: Tier(600, 1200), BUCKLING: Tier(900, 2400)},
}
# A candidate's whole certification (all studies) may not take more than this share of the maximum study times: a bound on a pathological candidate.
CANDIDATE_MAXIMUM_S = {"box": 7200.0, "ibeam": 7200.0, "channel": 9000.0}

RUN, EXTENDED, REFUSED, DENIED, SKIPPED = "RUN", "EXTENDED", "REFUSED", "DENIED_EXTENSION", "SKIPPED_NOT_CERTIFIABLE"
BUDGET_EXCEEDED = "BUDGET_EXCEEDED_PREDICTED"
NOT_RUN = "NOT_RUN_AFTER_UNIDENTIFIED_CLUSTER"
FAMILY_DENIAL_THRESHOLD = 2          # candidates of one family with an unidentifiable cluster after which the rest of the family gets no extension
UNIDENTIFIED = ("MODE_CORRELATION_UNCERTAIN", "MODE_LOST", "CLUSTER_CORRELATION_UNCERTAIN", "CLUSTER_TRUNCATED", "LOAD_ZONE_MODE")      # certification.MODE_OK is the complement


def midline_length_mm(family_key, design):
    """Length of the wall midlines of the section (mm): the shell mesh covers this times the boom length."""
    h, tw, tf = design["H"], design["tw"], design["tf"]
    width = design.get("W", design.get("bf"))
    if family_key == "box":
        return 2 * (width - tw) + 2 * (h - tf)
    if family_key == "ibeam":
        return (h - tf) + 2 * width
    return (h - tf) + 2 * (width - tw / 2)


def shell_dofs(family_key, design, size_m, coefficients=COST):
    h = size_m * 1e3
    return coefficients["dof_factor"] * 6.0 * midline_length_mm(family_key, design) * P.BOOM_LENGTH_M * 1e3 / (h * h)


def level_sizes_m(design, family_key="box"):
    start, count, _ = P.buckling_ladder(design, family_key)
    return [start / 2 ** i for i in range(count)]


def solve_seconds(dofs, size_m, backend, coefficients=COST, factor=1.0):
    iterations = coefficients["iterations_at_10mm"] * (0.010 / size_m) ** coefficients["iteration_exponent"]
    return factor * coefficients["seconds_per_dof_iteration"][backend] * dofs * iterations


def predict_ladder(family_key, design, backend="cuda", coefficients=COST):
    """Predicted wall time of one tracked buckling ladder, with the allowance for the cluster re-solve of the finest level.

    {levels: [{size_m, dofs, seconds}], central_s, low_s, high_s}. ``backend`` is "cuda" or "cpu" (AUTO is the device when it is present)."""
    sizes = level_sizes_m(design, family_key)
    levels = []
    for i, size in enumerate(sizes):
        dofs = shell_dofs(family_key, design, size, coefficients)
        factor = coefficients["finest_mode_factor"] if i == len(sizes) - 1 else 1.0
        levels.append({"size_m": size, "dofs": dofs, "seconds": solve_seconds(dofs, size, backend, coefficients, factor)})
    resolve = coefficients["resolve_factor"] * levels[-1]["seconds"]
    central = sum(level["seconds"] for level in levels) + resolve
    low, high = coefficients["range"]
    return {"levels": levels, "resolve_s": resolve, "central_s": central, "low_s": low * central, "high_s": high * central}


class Budget:
    """Per-campaign budget decisions and their record. Thread-safe: certifications of several candidates run concurrently."""

    def __init__(self, scale=1.0, backend="cuda", coefficients=COST, tiers=TIERS):
        if scale <= 0 or not math.isfinite(scale):
            raise ValueError("positive finite budget scale required")
        self.scale, self.backend, self.coefficients, self.tiers = scale, backend, coefficients, tiers
        self.lock = threading.Lock()
        self.records = []
        self._ratios = {}           # candidate -> [actual / central] of its completed studies
        self._denied = set()        # candidates with an unidentifiable cluster
        self._unidentified = {}     # family -> set of such candidates

    def tier(self, family_key, kind):
        t = self.tiers[family_key][kind]
        return t.normal_s * self.scale, t.maximum_s * self.scale

    def speed(self, candidate):
        """Slowness measured on the earlier studies of this candidate, in [1, 3]: it can only lengthen a grant."""
        with self.lock:
            ratios = self._ratios.get(candidate, [])
        return min(3.0, max(1.0, statistics.median(ratios))) if ratios else 1.0

    def plan(self, candidate, family_key, design, kind, name, *, remaining_s=None):
        """Decision for one study. Returns a dict: decision, granted_s (None when refused), prediction, tier and the reason."""
        normal, maximum = self.tier(family_key, kind)
        out = {"candidate": candidate, "family": family_key, "study": name, "kind": kind, "normal_s": normal, "maximum_s": maximum, "model_version": self.coefficients["version"]}
        if kind != BUCKLING:
            out.update(decision=RUN, granted_s=normal, reason="static and modal studies: fixed tier (seconds to a minute at the finest level)")
        else:
            prediction = predict_ladder(family_key, design, self.backend, self.coefficients)
            out["prediction"] = {k: prediction[k] for k in ("central_s", "low_s", "high_s", "resolve_s")}
            out["prediction"]["finest_dofs"] = prediction["levels"][-1]["dofs"]
            if prediction["low_s"] > maximum:
                out.update(decision=REFUSED, granted_s=None, reason=f"{BUDGET_EXCEEDED}: optimistic cost {prediction['low_s']:.0f} s exceeds the maximum {maximum:.0f} s")
            elif candidate in self._denied:
                out.update(decision=SKIPPED, granted_s=None, reason="not run: an earlier ladder of this candidate ended with an unidentifiable cluster, the candidate cannot be certified")
            elif len(self._unidentified.get(family_key, ())) >= FAMILY_DENIAL_THRESHOLD:
                out.update(decision=DENIED, granted_s=normal,
                           reason=f"extension denied for the family: {len(self._unidentified[family_key])} candidates ended with an unidentifiable cluster (a region of the design space, not one candidate)")
            elif prediction["high_s"] <= normal:
                out.update(decision=RUN, granted_s=normal, reason="predicted cost fits the normal budget")
            else:
                speed = self.speed(candidate)
                grant = min(maximum, 1.1 * prediction["high_s"] * speed)
                out.update(decision=EXTENDED, granted_s=max(normal, grant), speed=speed,
                           reason=f"predicted {prediction['central_s']:.0f} s (up to {prediction['high_s']:.0f} s) exceeds the normal budget {normal:.0f} s; "
                                  f"granted {max(normal, grant):.0f} s of at most {maximum:.0f} s")
        if remaining_s is not None and out["granted_s"] is not None:
            floor = out.get("prediction", {}).get("low_s", 0.0)
            if remaining_s < min(out["granted_s"], max(floor, 1.0)):
                out.update(decision=REFUSED, granted_s=None, reason=f"CAMPAIGN_TIME_BUDGET: {remaining_s:.0f} s remain, the study needs at least {max(floor, 1.0):.0f} s")
            else:
                out["granted_s"] = min(out["granted_s"], remaining_s)
        return out

    def finish(self, plan, seconds, outcome, mode_status=None):
        """Record what happened. The slowness of a completed buckling study (actual / central) informs the next study of the same candidate."""
        entry = dict(plan, seconds=seconds, outcome=outcome, mode_status=mode_status)
        central = plan.get("prediction", {}).get("central_s")
        if central:
            entry["actual_over_central"] = seconds / central
            entry["mispredicted"] = bool(seconds > plan["prediction"]["high_s"] or (plan.get("decision") in (RUN, EXTENDED) and outcome == "TIMEOUT"))
        with self.lock:
            self.records.append(entry)
            if central and outcome not in ("TIMEOUT", "REFUSED", "SKIPPED"):
                self._ratios.setdefault(plan["candidate"], []).append(seconds / central)
            if mode_status in UNIDENTIFIED:
                self._denied.add(plan["candidate"])
                self._unidentified.setdefault(plan.get("family"), set()).add(plan["candidate"])
        return entry

    def for_candidate(self, candidate):
        with self.lock:
            return [r for r in self.records if r["candidate"] == candidate]

    def summary(self):
        with self.lock:
            rows = list(self.records)
        counts = {}
        for r in rows:
            counts[r["decision"]] = counts.get(r["decision"], 0) + 1
        return {"studies": len(rows), "decisions": counts, "timeouts": sum(1 for r in rows if r.get("outcome") == "TIMEOUT"),
                "mispredicted": sum(1 for r in rows if r.get("mispredicted")), "scale": self.scale, "backend": self.backend, "model_version": self.coefficients["version"],
                "extensions": [{k: r.get(k) for k in ("candidate", "study", "decision", "granted_s", "seconds", "outcome", "reason")} for r in rows if r["decision"] in (EXTENDED, DENIED, REFUSED, SKIPPED)]}
