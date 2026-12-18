"""Evidence classes, constraint dominance, the two fronts and the family cost-skip rule (Phase 21). Standard library only.

The NSGA-II search (moo.py) works on screening values and Deb's constrained domination on the violation ``cv``; it never sees the classes below. They
are the language of the ARCHIVE, the FRONTS, the family decisions and the report: what a candidate IS, scientifically, after the evidence gathered about it.

  GLOBAL_PASS   every required GLOBAL gate of ``certification.certify`` passed on the nominal design (its numbers are the certified, conservative ones). It is not a
                complete certificate: the local zones are a separate gate and the state of the design (COMPLETE_PASS, GLOBAL_PASS_LOCAL_UNVERIFIED, ...) is ``design_status``.
  SCREENED      feasible at the screening level; evidence missing or not trustworthy. ``attempted`` records that a certification ran and ended
                UNVERIFIED (and why): the attempt neither rewards nor penalises the candidate, it stays a hypothesis.
  INFEASIBLE    a violation that is established: a certain gate FAIL, or a screening violation beyond the calibrated band. Ordered by ``cv``.
  TIMEOUT / SOLVER_FAILED / MODEL_INVALID
                execution outcomes (CENSORED evidence). They say nothing about the design: incomparable with everything, in no front, never learned
                from, and counted separately (``censored_counts``).

Domination (``dominates``), objectives (mass, vertical deflection), both minimised:

  * a censored candidate neither dominates nor is dominated;
  * INFEASIBLE never dominates a feasible class; every feasible class dominates INFEASIBLE; two INFEASIBLE are ordered by ``cv``;
  * SCREENED never dominates GLOBAL_PASS, whatever its mass: missing evidence is not an advantage;
  * among feasible classes the comparison is on INTERVAL terms, because a screened value is an estimate of another model: ``a`` dominates ``b`` when the
    mass of ``a`` is not larger and the CONSERVATIVE deflection of ``a`` is not larger than the OPTIMISTIC deflection of ``b`` (the screening value moved by
    the calibrated error band; the certified bounds for a certified candidate), with at least one strict inequality. The mass is exact on both sides.
    Intervals make the relation a strict partial order (irreflexive, asymmetric, transitive: tested), which a comparison of best estimates across
    different models would not.

Two fronts: ``certified_front`` (only GLOBAL_PASS: the result) and ``exploratory_front`` (GLOBAL_PASS + SCREENED: a hypothesis, never a result).
A certified candidate is never displaced by an unverified one.

The family cost-skip (``cost_skip``) replaces the Phase 20 rule 'a family more than 12 % heavier than the leader is not verified': a family may be left
unverified only if a GLOBAL_PASS candidate dominates the OPTIMISTIC IDEAL POINT of the family (its lowest mass and its lowest deflection, taken independently,
the deflection moved by the calibrated optimism). The skip is recorded as ``COST_SKIP`` (a decision about cost, with the round-0 evidence it rests on),
never as a statement that the family is infeasible or dominated by a design that was merely cheaper to evaluate.
"""
import hashlib
import json
import math
import threading

import problem as P
from store import atomic_json, read_json

GLOBAL_PASS, SCREENED, INFEASIBLE = "GLOBAL_PASS", "SCREENED", "INFEASIBLE"
CENSORED = ("TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID")
STATUSES = (GLOBAL_PASS, SCREENED, INFEASIBLE) + CENSORED
ORDER = {GLOBAL_PASS: 0, SCREENED: 1, INFEASIBLE: 2}
# The box is screened by the Timoshenko beam, a validated strong predictor (Phase 19: within 1-2 % of the shell). The interval used when a certified
# candidate is compared with a screened box point is deliberately wider than that measurement.
BEAM_DISPLACEMENT_BAND = 0.05
# Outside the range a screening model was calibrated on no band is supported: the deflection interval of such a candidate is unbounded, so it can neither dominate nor be dominated
# by a certified candidate, and it never contributes to the optimistic ideal point of a family (a sentinel, finite so that the JSON stays standard).
UNSUPPORTED_LOW, UNSUPPORTED_HIGH = 0.0, 1.0e9


def candidate_id(family, design):
    """Stable identity of a candidate: the family and a digest of its design (6 significant digits, as the CAD expression text). Independent of order,
    run and process; the same design is the same candidate in a resumed or replayed campaign."""
    text = family + "|" + ",".join(f"{name}={P.fmt_mm(design[name])}" for name in sorted(design))
    return f"{family}-{hashlib.sha1(text.encode()).hexdigest()[:8]}"


def candidate_name(family, design):
    """Readable label: 'ibeam bf40.0 H40.0 tw3.00 tf3.00'."""
    digits = {"bf": 1, "W": 1, "H": 1}
    return family + " " + " ".join(f"{name}{design[name]:.{digits.get(name, 2)}f}" for name in design)


def record(family, design, status, *, mass_kg, disp_m, disp_opt_m=None, disp_cons_m=None, cv=0.0, attempted=False, reason=None, level=None, **extra):
    """A candidate record. ``disp_opt_m`` / ``disp_cons_m`` default to the best estimate (no band)."""
    if status not in STATUSES:
        raise ValueError(f"unknown evidence status {status!r}")
    opt = disp_m if disp_opt_m is None else min(disp_opt_m, disp_m)
    cons = disp_m if disp_cons_m is None else max(disp_cons_m, disp_m)          # opt <= estimate <= cons: an interval, possibly of zero width
    out = {"id": candidate_id(family, design), "name": candidate_name(family, design), "family": family, "design": dict(design), "status": status,
           "attempted": bool(attempted), "reason": reason, "mass_kg": mass_kg, "disp_m": disp_m, "disp_opt_m": opt, "disp_cons_m": cons,
           "cv": cv, "level": level}
    out.update(extra)
    return out


def _pareto(a, b):
    better = False
    for x, y in zip(a, b):
        if x > y:
            return False
        if x < y:
            better = True
    return better


def dominates(a, b):
    """Does candidate record ``a`` dominate ``b``? See the module docstring for the order of the classes."""
    ca, cb = a["status"], b["status"]
    if ca in CENSORED or cb in CENSORED:
        return False
    ra, rb = ORDER[ca], ORDER[cb]
    if ra == 2 or rb == 2:
        return a["cv"] < b["cv"] if ra == rb else rb == 2
    if ra > rb:
        return False                                   # unverified never displaces certified
    return _pareto((a["mass_kg"], a["disp_cons_m"]), (b["mass_kg"], b["disp_opt_m"]))


def front(records, classes):
    members = [r for r in records if r["status"] in classes]
    return [a for a in members if not any(dominates(b, a) for b in members if b is not a)]


def certified_front(records):
    return sorted(front(records, (GLOBAL_PASS,)), key=lambda r: r["mass_kg"])


def exploratory_front(records):
    return sorted(front(records, (GLOBAL_PASS, SCREENED)), key=lambda r: r["mass_kg"])


def censored_counts(records):
    """Execution outcomes by family: reported separately, never part of a front or of any learned statistic."""
    out = {}
    for r in records:
        if r["status"] in CENSORED:
            out.setdefault(r["family"], {}).setdefault(r["status"], 0)
            out[r["family"]][r["status"]] += 1
    return out


def ideal_point(records, family):
    """Optimistic ideal point of a family from its screened-feasible candidates: lowest mass and lowest (band-corrected) deflection, independently."""
    mine = [r for r in records if r["family"] == family and r["status"] in (SCREENED, GLOBAL_PASS)]
    if not mine:
        return None
    return {"mass_kg": min(r["mass_kg"] for r in mine), "disp_opt_m": min(r["disp_opt_m"] for r in mine), "candidates": len(mine)}


def cost_skip(records, family):
    """May the further verification rounds of ``family`` be skipped for cost? Only if a GLOBAL_PASS candidate dominates the optimistic ideal point of the
    family. Returns the decision with the evidence it rests on; ``skip`` is False when there is no certified candidate or the family is not dominated."""
    ideal = ideal_point(records, family)
    certified = [r for r in records if r["status"] == GLOBAL_PASS and r["family"] != family]
    if ideal is None:
        return {"skip": False, "reason": "NO_SCREENED_CANDIDATE", "ideal": None}
    if not certified:
        return {"skip": False, "reason": "NO_CERTIFIED_LEADER", "ideal": ideal}
    for leader in sorted(certified, key=lambda r: r["mass_kg"]):
        if _pareto((leader["mass_kg"], leader["disp_cons_m"]), (ideal["mass_kg"], ideal["disp_opt_m"])):
            return {"skip": True, "reason": "COST_SKIP", "leader": leader["id"], "leader_point": [leader["mass_kg"], leader["disp_cons_m"]],
                    "ideal": ideal, "note": "a certified candidate dominates the optimistic ideal point of the family; a decision about cost, not a finding about the family"}
    return {"skip": False, "reason": "NOT_DOMINATED", "ideal": ideal,
            "nearest": min(certified, key=lambda r: abs(r["mass_kg"] - ideal["mass_kg"]))["id"]}


LEVEL_RANK = {None: 0, "T4": 0, "F1": 1, "F2": 2, "F3": 3, "F4": 4, "GLOBAL_PASS": 5}


class Archive:
    """Every candidate the campaign has looked at, one record per stable identity, persisted atomically.

    ``put`` merges: later evidence replaces earlier values of the same field (a screened record becomes certified), and ``history`` keeps the ordered stage
    events of the candidate so that a decision can always be traced. Evidence never goes backwards: a record from a LOWER fidelity level than the one already held
    (a screening re-evaluation of a certified design) only adds a history entry. ``mark_attempt`` records a certification that did not conclude (UNVERIFIED, TIMEOUT,
    SOLVER_FAILED, MODEL_INVALID): the candidate keeps its class (a hypothesis stays a hypothesis), the attempt and its reason are remembered."""

    def __init__(self, path=None):
        self.path = path
        self.records = {}
        self.lock = threading.RLock()
        data = read_json(path) if path else None
        if data:
            self.records = {r["id"]: r for r in data.get("candidates", [])}

    def put(self, rec, event=None):
        with self.lock:
            old = self.records.get(rec["id"], {})
            history = list(old.get("history", []))
            history.append({"status": rec["status"] if LEVEL_RANK.get(rec.get("level"), 0) >= LEVEL_RANK.get(old.get("level"), 0) else old.get("status"),
                            "event": event or rec.get("level")})
            if old and LEVEL_RANK.get(rec.get("level"), 0) < LEVEL_RANK.get(old.get("level"), 0):
                merged = dict(old)                               # lower fidelity than the evidence already held: no change of class or values
            else:
                merged = dict(old)
                merged.update({k: v for k, v in rec.items() if v is not None or k not in old})
            merged["history"] = history[-24:]
            self.records[rec["id"]] = merged
            return merged

    def mark_attempt(self, cid, outcome, reason, open_gates=None):
        with self.lock:
            rec = self.records.get(cid)
            if rec is None:
                return None
            rec["attempted"] = True
            rec["attempt"] = {"outcome": outcome, "reason": reason, "open_gates": open_gates}
            if rec["status"] == SCREENED:
                rec["reason"] = reason
            rec.setdefault("history", []).append({"status": rec["status"], "event": f"attempt:{outcome}"})
            rec["history"] = rec["history"][-24:]
            return rec

    def get(self, cid):
        with self.lock:
            return self.records.get(cid)

    def all(self):
        with self.lock:
            return [self.records[k] for k in sorted(self.records)]

    def counts(self):
        out = {}
        for r in self.all():
            out.setdefault(r["family"], {}).setdefault(r["status"], 0)
            out[r["family"]][r["status"]] += 1
        return out

    def fronts(self):
        records = self.all()
        return {"certified": [r["id"] for r in certified_front(records)], "exploratory": [r["id"] for r in exploratory_front(records)]}

    def save(self):
        if self.path:
            records = self.all()
            atomic_json(self.path, {"version": 1, "candidates": records, "counts": self.counts(), "fronts": self.fronts(), "censored": censored_counts(records)})
