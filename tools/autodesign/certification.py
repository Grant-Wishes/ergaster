"""Evidence-chain certification for thin-wall booms (Phase 19, family policies in Phase 20, local gate in Phase 23E).

A gate is PASS, FAIL (physical violation, certain even at the optimistic end of its uncertainty), UNVERIFIED (not enough or not trustworthy
evidence) or an execution status (SOLVER_FAILED, TIMEOUT, MODEL_INVALID). Execution failures are never physical infeasibility. Beam values and
learned beam->shell discrepancies guide the search; they appear nowhere in this module's pass conditions.

The state of a DESIGN is one of INFEASIBLE (any gate FAIL, global or local), UNVERIFIED (evidence missing on a global gate),
GLOBAL_PASS_LOCAL_UNVERIFIED (every global gate PASS, the local zones not established) or COMPLETE_PASS (every global gate and both local zones
PASS); ``outcome``/``verified`` keep the verdict of the GLOBAL chain (GLOBAL_PASS is not a complete certificate), ``design_status`` is the state of
the design (docs/AUTODESIGN_CERTIFICATION_POLICY.md). Robustness is a separate attribute of the global level only.

The shell numerical gates run Ergaster's own VerificationStudy at three or more shell sizes (10, 5, 2.5 mm; four for buckling):

  geometry          family rules (cavity, clear web)
  displacement      section (end-region) displacement magnitude under the vertical design load, conservative bound
  stress_nominal_support  RAW free-field envelope over [D, L-D] fitted and extrapolated to the support (hot-spot-stress practice) and combined with
                    the nominal shear; the governing metric must be CONVERGED (or HOTSPOT_BOUNDED through its geometric tail), against
                    ``problem.SIGMA_ALLOW``. Both load cases
  modal             tracked lowest mode: correlated by MAC / subspace capture, converged, lower bound >= f_min
  buckling          tracked critical mode for both load patterns: identity established, converged, bound >= factor. LINEAR eigenvalue of the PERFECT
                    geometry, no imperfection, no knock-down; it is not a collapse strength
  t10               Beam/Shell/T10 classified comparison on one revision: equivalence preconditions and the section displacement of the solid
  support_zone, load_introduction   (``local="always"``) local linearized stress of the zone through the wall thickness (local_stress.py)

Reported but not certified: the global raw peak (with its status and origin) and the load-introduction zone x in [L - max(W,H), L] of the GLOBAL
model (its local stress is the load_introduction gate when the local gate runs).
"""
import math
import shutil
import time
from pathlib import Path

import budget as B
import evidence
import policy as POL
import problem as P
from evaluator import Evaluator, LEVELS
from labclient import LabHost, LabError, failure_outcome

PASS, FAIL, UNVERIFIED = "PASS", "FAIL", "UNVERIFIED"
GLOBAL_PASS = "GLOBAL_PASS"       # every required GLOBAL gate passed: not a complete certificate (the local zones are separate)
STRESS_OK = {"CONVERGED"}
# Statuses whose numbers may establish a violation although the series is not converged (see ``stress_gate``).
VIOLATION_STATUSES = {"SINGULARITY_SUSPECTED", "HOTSPOT_SENSITIVE"}
# Identity of the critical mode (or cluster) is established. TRACKED_CLUSTER / CLUSTER_SPLIT / CLUSTER_MERGED: the critical factor is the
# cluster minimum and the subspace of the cluster is stable. Every other status (UNCERTAIN, TRUNCATED, LOST, LOAD_ZONE_MODE) is UNVERIFIED.
MODE_OK = {"TRACKED", "MODE_ORDER_CHANGED", "TRACKED_CLUSTER", "CLUSTER_SPLIT", "CLUSTER_MERGED"}
BAND_LIMIT = .25            # an uncertainty band above 25 % of the value is not evidence
# A Beam limitation that the closed-form Vlasov model explains (open sections) is not a candidate failure.
OK_CLASSES = {"AGREEMENT", "DISCRETIZATION_DIFFERENCE", "EXPECTED_MODEL_DIFFERENCE", "EXPECTED_OPEN_SECTION_BEAM_LIMITATION"}


def levels_of(record):
    return record.get("evidence", {}).get("levels", [])


def usable(record):
    """Trustworthy numbers: solves converged to their tolerances and a non-diverging refinement sequence."""
    if not record.get("ok"):
        return False, "study did not run"
    result = record["evidence"]
    levels = levels_of(record)
    if len(levels) < 3:
        return False, "fewer than three correlated refinement levels"
    if any(not level.get("converged") or not math.isfinite(level.get("value", math.nan))
           or level.get("residual", math.inf) > level.get("solver_tolerance", 0) for level in levels):
        return False, "a solve did not converge to its recorded tolerance"
    if result.get("trend") == "DIVERGING":
        return False, "refinement sequence diverges"
    return True, ""


def conservative(record, upper, magnitude=False):
    """({fine, band, optimistic, conservative}, '') or (None, reason).

    band = max(twice the last refinement change, GCI). Evidence whose band exceeds 25 % of the value
    is not accepted: the number would be mostly uncertainty. Not a safety factor on the physics."""
    ok, why = usable(record)
    if not ok:
        return None, why
    levels = levels_of(record)
    fine, medium = levels[-1]["value"], levels[-2]["value"]
    if magnitude:                      # signed responses (a downward displacement is negative): compare magnitudes
        fine, medium = abs(fine), abs(medium)
    band = max(2 * abs(fine - medium), record["evidence"].get("GCI_absolute", 0) or 0)
    # Same-sign increments: cover the remaining geometric tail |d| R/(1-R) (x1.25), R the larger of the last two ratios, so an
    # accelerating or slowly decaying sequence is not under-bounded. Increments that hardly decay (R >= 0.8) carry no bound.
    steps = [levels[i + 1]["value"] - levels[i]["value"] for i in range(len(levels) - 1)]
    if magnitude:
        steps = [abs(levels[i + 1]["value"]) - abs(levels[i]["value"]) for i in range(len(levels) - 1)]
    if len(steps) >= 2 and steps[-1] * steps[-2] > 0 and steps[-2] != 0:
        ratio = abs(steps[-1] / steps[-2])
        if len(steps) >= 3 and steps[-2] * steps[-3] > 0 and steps[-3] != 0:
            ratio = max(ratio, abs(steps[-2] / steps[-3]))
        if ratio >= .8 and abs(steps[-1]) > 1e-3 * max(abs(fine), 1e-300):
            return None, f"increments do not decay (ratio {ratio:.2f}): no bound can be stated"
        if ratio > 2 / 3:
            band = max(band, 1.25 * abs(steps[-1]) * ratio / (1 - ratio))
    if fine != 0 and band > BAND_LIMIT * abs(fine):
        return None, f"discretization band {band:.3g} exceeds {BAND_LIMIT:.0%} of {fine:.3g}"
    return {"fine": fine, "band": band, "optimistic": fine - band if upper else fine + band,
            "conservative": fine + band if upper else fine - band,
            "criterion_met": bool(record["evidence"].get("criterion_met"))}, ""


def verdict_for(values, limit, upper):
    """PASS when the conservative end meets the limit, FAIL when even the optimistic end violates it."""
    if values is None:
        return UNVERIFIED
    ok_c = values["conservative"] <= limit if upper else values["conservative"] >= limit
    ok_o = values["optimistic"] <= limit if upper else values["optimistic"] >= limit
    return PASS if ok_c else UNVERIFIED if ok_o else FAIL


def failed(record):
    return not record.get("ok")


def gate(status, **info):
    return {"status": status, **info}


def numeric_gate(record, limit, upper, magnitude=False):
    values, why = conservative(record, upper, magnitude)
    return gate(verdict_for(values, limit, upper), limit=limit, reason=why or None, **(values or {}))


def nominal_shear(family, design, lateral):
    """Conservative nominal shear stress F / (area of the shear-carrying walls), Pa. It never coincides with the
    maximum axial fibre stress, so combining it as sqrt(sigma^2 + 3 tau^2) is conservative."""
    h, tw, tf = design["H"], design["tw"], design["tf"]
    width = design.get("W", design.get("bf"))
    if lateral:
        area = 2 * tf * (width if family == "box" else width - (tw if family == "channel" else 0))
    else:
        area = (2 if family == "box" else 1) * tw * h
    return P.TIP_LOAD_N / (area * 1e-6)


def stress_gate(record, limit, tau=0.0):
    """Governing stress metric: the nominal support stress combined with the nominal shear, sqrt(s^2 + 3 t^2).

    CONVERGED certifies with the conservative band of ``conservative`` (which already covers an accelerating tail).
    HOTSPOT_SENSITIVE (geometrically decaying increments with ratio 0.6..0.8, typically a maximum sampled at a region
    edge) may certify only through the geometric tail bound |d| R/(1-R) (x1.25), marked HOTSPOT_BOUNDED.
    SINGULARITY_SUSPECTED and UNVERIFIED never certify. A series that is not CONVERGED can still establish a VIOLATION, but only when its status says
    what the numbers are worth: SINGULARITY_SUSPECTED (increments of one sign that do not decay: every later level is at least as high, so the
    finest value minus the band is a lower bound of the limit) and an unbounded HOTSPOT_SENSITIVE (the band covers the oscillation) are FAIL when the
    OPTIMISTIC end of the band is above the limit. An UNVERIFIED status is never FAIL: its numbers may be an artifact (a straight-line extrapolation
    that does not describe the field, too few elements, an alternating series that has not settled), and an established violation needs evidence."""
    result = record["evidence"]
    stress = result.get("stress_evidence", {})
    status = stress.get("status", "UNVERIFIED")
    values, why = conservative(record, True)
    bounded = status == "HOTSPOT_SENSITIVE" and values is not None and 0 < stress.get("increment_ratio", 0) < .8
    if bounded:
        levels = levels_of(record)
        ratio = stress["increment_ratio"]
        band = max(values["band"], 1.25 * abs(levels[-1]["value"] - levels[-2]["value"]) * ratio / (1 - ratio))
        values = dict(values, band=band, conservative=values["fine"] + band, optimistic=values["fine"] - band)
    if values is not None and tau:        # equivalent stress with the nominal shear (it never coincides with the fibre maximum)
        values = {key: (math.sqrt(value ** 2 + 3 * tau ** 2) if key in ("fine", "optimistic", "conservative") else value)
                  for key, value in values.items()}
    out = gate(verdict_for(values, limit, True), limit=limit, stress_status=status, reason=why or None,
               nominal_shear_Pa=tau or None, **(values or {}))
    if bounded:
        out["evidence_strength"] = "HOTSPOT_BOUNDED"
    elif status not in STRESS_OK:
        establishes = status in VIOLATION_STATUSES
        out["status"] = FAIL if establishes and values and values["optimistic"] > limit else UNVERIFIED
        out["reason"] = f"governing stress metric is {status}"
    return out


def lowest_factor_record(record):
    """The identity-free series: the lowest factor of every level (mode index 0), with its own Celik GCI. It needs no mode correlation:
    by the min-max principle the lowest eigenvalue of a conforming discretization converges from above whatever the mode shapes do."""
    levels = levels_of(record)
    series = [dict(level, value=level.get("mode", {}).get("lowest_value", level["value"])) for level in levels]
    values = [level["value"] for level in series]
    gci = evidence.celik_gci(values, [level["resolution"] for level in series])
    shadow = {"ok": record.get("ok"), "evidence": dict(record["evidence"], levels=series, GCI_absolute=(gci or {}).get("gci_abs", 0.0))}
    return shadow


def mode_gate(record, limit, upper=False):
    """Tracked physical mode / cluster. The certified bound is the MORE CONSERVATIVE of two conservative bounds: that of the tracked series
    (identity evidence: MAC or subspace capture) and that of the identity-free lowest-factor series. The identity evidence licenses the use of a
    convergence band; it does not make the value friendlier."""
    result = record["evidence"]
    tracking = result.get("mode_tracking", {})
    tracked, why = conservative(record, upper)
    lowest, why_lowest = conservative(lowest_factor_record(record), upper) if record.get("ok") else (None, "study did not run")
    values = None
    if tracked is not None and lowest is not None:
        values = tracked if (tracked["conservative"] <= lowest["conservative"]) == (not upper) else lowest
        values = dict(values, tracked_conservative=tracked["conservative"], lowest_factor_conservative=lowest["conservative"],
                      binding="tracked" if values is tracked else "lowest_factor")
    cluster = tracking.get("cluster", {})
    levels = levels_of(record)
    out = gate(verdict_for(values, limit, upper), limit=limit, mode_status=tracking.get("status"),
               minimum_mac=tracking.get("minimum_mac"), order_switches=tracking.get("order_switches"),
               dropped_levels=result.get("dropped_levels"), reason=why or why_lowest or None, **(values or {}))
    out["cluster"] = {"members": cluster.get("members"), "window": cluster.get("window"), "complete": cluster.get("complete"),
                      "splits": cluster.get("splits"), "merges": cluster.get("merges"), "subspace_minimum": cluster.get("subspace_minimum"),
                      "critical_factor_rule": cluster.get("critical_factor_rule"),
                      "levels": [{"resolution": l.get("resolution"), "critical_factor": l.get("value"), "lowest_factor": l.get("mode", {}).get("lowest_value"),
                                  "match_to_previous": l.get("mode", {}).get("mac_previous"), "cluster_size": l.get("mode", {}).get("cluster_size"),
                                  "identity_span": l.get("mode", {}).get("identity_span"), "subspace_min": l.get("mode", {}).get("subspace_min"),
                                  "load_zone_energy": l.get("mode", {}).get("load_zone_energy")} for l in levels]}
    if tracking.get("status") not in MODE_OK:
        out["status"] = UNVERIFIED
        out["reason"] = f"{tracking.get('status')}: the critical mode or cluster is not reliably identified (BUCKLING_UNVERIFIED)"
    return out


def explain(output):
    """One plain sentence per non-passing gate, in the vocabulary an agent can act on: a model limitation is not a failure."""
    lines = []
    for name, g in output["gates"].items():
        status, reason = g["status"], g.get("reason") or ""
        if status in (PASS, "NOT_REQUIRED"):
            continue
        if status in ("TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID"):
            lines.append(f"{name}: {status} - an execution outcome (campaign budget, solver or model validity), never physical infeasibility; the evidence is incomplete, not negative")
        elif status == FAIL:
            lines.append(f"{name}: physical constraint violated even at the optimistic end of its discretization band")
        elif name.startswith("buckling") or name == "modal":
            lines.append(f"{name}: {g.get('mode_status')} - the critical mode or cluster is not reliably identified or the band is unusable: UNVERIFIED, not a failure of the design")
        elif name.startswith("stress"):
            lines.append(f"{name}: governing stress metric is {g.get('stress_status')}: unverified metric (a singular or hot-spot peak is never certified)")
        elif name == "t10":
            lines.append(f"t10: {'; '.join(g.get('reasons') or [reason or status])} - " + ("model invalid for the wall resolution" if "THIN_WALL" in str(g) else "solid cross-check not satisfied"))
        elif status in ("TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID"):
            lines.append(f"{name}: {status} - an execution outcome, never physical infeasibility")
        else:
            lines.append(f"{name}: {status} {reason}".strip())
    if output.get("family_policy", {}).get("beam_role") == POL.ADVISORY:
        lines.append("beam: advisory for this family (no warping torsion, no shear-centre kinematics): a Beam/Shell disagreement is not a failure")
    return lines


def private_project(base, workdir, name):
    """A host owns its project directory (a writer lock): every host that runs while other certifications of the same family are active works on its own copy."""
    if workdir is None:
        return base
    Path(workdir).mkdir(parents=True, exist_ok=True)
    project = Path(workdir) / f"{name}.lab"
    if project.exists():
        shutil.rmtree(project)
    Path(str(project) + ".writer.lock").unlink(missing_ok=True)
    shutil.copytree(base, project)
    return project


def beam_advisory(exe, base, ids, design, *, compute="auto", timeout=300, deadline=None, workdir=None, tag="advisory"):
    """What the beam says and how the classified comparison explains where it differs from the shell (reported, never gated).

    Beam and shell F3 on one revision with modal pairing by shape. EXPECTED_OPEN_SECTION_BEAM_LIMITATION is an explained limitation, not a
    candidate failure; UNEXPLAINED is listed for the reader and still never changes a verdict."""
    reg = P.certified_regions(design)
    out = {"role": POL.policy_for(ids["family"]).beam_role, "cases": {}}
    with LabHost(exe, private_project(base, workdir, f"verify-{tag}-advisory"), "advisory", request_timeout=timeout, solve_timeout=timeout, compute=compute, deadline=deadline) as host:
        ev = Evaluator(host, ids)
        ev._ensure_budget(6)
        beam = ev.evaluate(design, "F1")
        beam_modal = ev.modal(LEVELS["F1"], modes=4)
        shell = ev.evaluate(design, "F3")
        shell_modal = ev.modal(ev.level_for(design, "F3"), modes=4)
        out["beam"] = {"disp_z_m": beam["disp_z_m"], "disp_y_m": beam["disp_y_m"], "f_modal_Hz": beam_modal["modal_Hz"], "mass_kg": beam["mass_kg"]}
        out["shell_F3"] = {"disp_z_m": shell["disp_z_m"], "disp_y_m": shell["disp_y_m"], "f_modal_Hz": shell_modal["modal_Hz"]}
        for case, lateral in (("vertical", False), ("lateral", True)):
            extra = {} if lateral else {"beam_modal": beam_modal["modal_result_id"], "shell_modal": shell_modal["modal_result_id"]}
            report = host.data("structural.fidelity.compare", beam=beam["result_ids"][case], shell=shell["result_ids"][case],
                               axis=1 if lateral else 2, stress_axis=0, section_lo=reg["section"][0], section_hi=reg["section"][1],
                               stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1], **extra)
            classes = {}
            unexplained = []
            for row in report["quantities"]:
                for pair, value in row["pairs"].items():
                    if pair != "shell_vs_beam":
                        continue
                    classes.setdefault(value["classification"], []).append(row["name"])
                    if value["classification"] == "UNEXPLAINED":
                        unexplained.append(row["name"])
            out["cases"][case] = {"preconditions_satisfied": report["equivalence_preconditions_satisfied"], "classes": classes,
                                  "open_section": report.get("open_section"), "mode_pairs": report.get("mode_pairs", []),
                                  "unexplained_quantities": unexplained + [f"mode {p['beam_mode']}" for p in report.get("mode_pairs", []) if p["classification"] == "UNEXPLAINED"]}
    out["limitation_rows"] = sorted({row for c in out["cases"].values() for row in c["classes"].get("EXPECTED_OPEN_SECTION_BEAM_LIMITATION", [])})
    out["statement"] = ("Beam advisory disagreement is not a failure: the differences listed in limitation_rows are explained by the missing warping torsion / shear-centre "
                        "kinematics; the shell decides. Nothing here enters a verdict.")
    return out


def region_report(exe, base, ids, design, *, compute="auto", timeout=300, deadline=None, workdir=None, tag="regions"):
    """Stress by semantic region (web, flanges) from one shell solve per load case: reported for engineering interpretation, never certified.

    Per region: the nominal support stress (RAW slab envelope extrapolated to the support), the RAW maximum, the mean and the element count, over the free-field
    span. Each region is queried on its own; a region that cannot be evaluated says so. The global raw peak stays in the certification record."""
    boxes = P.region_boxes(ids["family"], design)
    out = {"role": "reported; not certified", "level": "F3 (5 mm shell)", "regions": list(boxes), "cases": {}}
    with LabHost(exe, private_project(base, workdir, f"verify-{tag}-regions"), "regions", request_timeout=timeout, solve_timeout=timeout, compute=compute, deadline=deadline) as host:
        ev = Evaluator(host, ids)
        ev._ensure_budget(2)
        metrics = ev.evaluate(design, "F3")
        for case in ("vertical", "lateral"):
            rid, rows = metrics["result_ids"][case], {}
            for name, (lo, hi) in boxes.items():
                row = {}
                try:
                    for key, statistic in (("nominal_support_Pa", 3), ("raw_max_Pa", 0), ("mean_Pa", 1)):
                        data = host.data("structural.result.region", id=rid, lo=lo, hi=hi, axis=0, statistic=statistic)
                        row[key] = data["value_Pa"]
                        row["elements"] = data["region"]["elements"]
                        if statistic == 3:
                            row["fit_relative_rms"] = data.get("nominal_support", {}).get("fit_relative_rms")
                except LabError as err:
                    row["error"] = str(err)
                rows[name] = row
            out["cases"][case] = rows
    return out


def summarize(records):
    return {key: {"ok": value.get("ok"), "outcome": value.get("outcome"), "error": value.get("error"),
                  "confidence": value.get("evidence", {}).get("confidence"),
                  "trend": value.get("evidence", {}).get("trend"),
                  "criterion_met": value.get("evidence", {}).get("criterion_met"),
                  "levels": [{"resolution": l.get("resolution"), "value": l.get("value"), "elements": l.get("elements"),
                              "dofs": l.get("dofs"), "mode": l.get("mode"), "raw_peak_Pa": l.get("raw_peak_Pa"),
                              "raw_peak_position_m": l.get("peak_position_m"), "peak_origin": l.get("peak_origin"),
                              "region_mean_Pa": l.get("region_mean_Pa"), "region_percentile_Pa": l.get("region_percentile_Pa"),
                              "recovery_error": l.get("recovery_error"), "region_elements": l.get("region_elements")}
                             for l in levels_of(value)],
                  "stress_evidence": value.get("evidence", {}).get("stress_evidence"),
                  "mode_tracking": value.get("evidence", {}).get("mode_tracking"),
                  "dropped_levels": value.get("evidence", {}).get("dropped_levels"),
                  "gci_absolute": value.get("evidence", {}).get("GCI_absolute"),
                  "evidence_verified": value.get("evidence", {}).get("evidence_verified")}
            for key, value in records.items()}


def overall(gates):
    """Precedence (Phase 21): a CERTAIN physical FAIL, then an execution outcome, then missing evidence.

    A gate is FAIL only when even the optimistic end of its discretization band violates the limit (``verdict_for``), so the violation is established by
    the evidence already in hand: a TIMEOUT of a later gate cannot undo it and must not hide it. An execution outcome without a certain FAIL leaves the
    candidate censored (the evidence is incomplete, not negative); missing evidence without either is UNVERIFIED."""
    statuses = {name: g["status"] for name, g in gates.items()}
    for name, status in statuses.items():
        if status == FAIL:
            return "INFEASIBLE", name
    for execution in ("TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID"):
        if execution in statuses.values():
            return execution, next(n for n, s in statuses.items() if s == execution)
    for name, status in statuses.items():
        if status == UNVERIFIED:
            return "UNVERIFIED", name
    return GLOBAL_PASS, "ALL_EXPLICIT_GATES_PASSED"


def status_summary(gates):
    """Every non-passing gate with its status: the reason of the outcome is the whole list, never only the first entry."""
    return {name: g["status"] for name, g in gates.items() if g["status"] not in (PASS, "NOT_REQUIRED")}


def execution_gate(record, modal=False):
    """A study that did not produce evidence: the failure keeps its own name and is never infeasibility."""
    outcome = record.get("outcome", "SOLVER_FAILED")
    if outcome in (B.BUDGET_EXCEEDED, B.NOT_RUN):       # not started by decision of the budget policy: the evidence is missing, it is not an execution failure
        return gate(UNVERIFIED, outcome=outcome, detail=outcome, reason=record.get("error"), budget=record.get("budget"))
    detail = outcome
    if modal:
        detail = {"TIMEOUT": "MODAL_TIMEOUT", "MODEL_INVALID": "MODAL_MODEL_INVALID"}.get(outcome, "MODAL_SOLVER_FAILED")
    return gate(outcome if outcome in ("TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID") else "SOLVER_FAILED",
                outcome=outcome, detail=detail, error=record.get("error"))


def t10_gate(exe, base, ids, design, timeout, compute, gpu_slots, deadline, limits, require_modal=False, workdir=None, tag="t10"):
    """Beam, shell and solid on ONE revision in one session; classified comparison, then the solid's own limit.

    The host owns its project directory (a writer lock), so it works on a private copy: certifications that run concurrently
    on one family share the base project and must never open it."""
    reg = P.certified_regions(design)
    project = Path(workdir) / f"verify-{tag}-t10.lab" if workdir is not None else base
    if workdir is not None:
        Path(workdir).mkdir(parents=True, exist_ok=True)
        if project.exists():
            shutil.rmtree(project)
            Path(str(project) + ".writer.lock").unlink(missing_ok=True)
        shutil.copytree(base, project)
    with LabHost(exe, project, "certify-t10", request_timeout=timeout, compute=compute, solve_timeout=timeout,
                 gpu_slots=gpu_slots, deadline=deadline) as host:
        evaluator = Evaluator(host, ids)
        beam = evaluator.evaluate(design, "F1", modal=True)
        shell = evaluator.evaluate(design, "F3")
        solid = evaluator.evaluate(design, "F4", modal=False)
        reports, status, reasons = {}, PASS, []
        for case, lateral in (("vertical", False), ("lateral", True)):
            report = host.data("structural.fidelity.compare", beam=beam["result_ids"][case], shell=shell["result_ids"][case],
                               solid=solid["result_ids"][case], axis=1 if lateral else 2, stress_axis=0,
                               section_lo=reg["section"][0], section_hi=reg["section"][1],
                               stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1])
            reports[case] = report
            rows = {row["name"]: row for row in report["quantities"]}
            if not report["equivalence_preconditions_satisfied"]:
                status = FAIL if status == PASS else status
                reasons.append(f"{case}: equivalence precondition violated (IDEALIZATION_MISMATCH)")
            pairs = rows["end_section_displacement"]["pairs"]
            for pair in ("solid_vs_shell", "solid_vs_beam"):
                if pairs.get(pair, {}).get("classification") not in OK_CLASSES:
                    status = UNVERIFIED if status == PASS else status
                    reasons.append(f"{case}: {pair} section displacement is {pairs.get(pair, {}).get('classification')}")
            allowance = pairs.get("solid_vs_shell", {}).get("allowance_discretization", 0.0)
            solid_disp = solid["disp_y_m" if lateral else "disp_z_m"]
            if lateral:
                continue
            if solid_disp * (1 + allowance) > limits["delta_max"]:
                status = FAIL if solid_disp > limits["delta_max"] else (UNVERIFIED if status == PASS else status)
                reasons.append(f"solid section displacement {solid_disp * 1e3:.4f} mm against {limits['delta_max'] * 1e3:.3f} mm")
        out = gate(status, reasons=reasons, comparison=reports, solid_mesh_size_m=LEVELS["F4"].size_m,
                   solid_displacement_m={"vertical": solid["disp_z_m"], "lateral": solid["disp_y_m"]},
                   solid_stress="NOT_COMPARABLE when the solid element size exceeds twice the wall thickness",
                   modal_t10="SKIPPED: advisory; shell and beam tracked modes govern the frequency gate")
        out["mass_kg"] = {"beam": beam["mass_kg"], "shell": shell["mass_kg"], "solid": solid["mass_kg"]}
        # The tracked shell mode is checked against an independent model: a consistent tracker can still follow a wrong mode.
        out["frequency_cross_check"] = {"beam_modal_Hz": beam.get("f1_modal_Hz"),
                                        "note": "open sections differ by torsion/warping; compared with the tracked shell frequency by the caller"}
        if require_modal:
            try:
                modal = evaluator.modal(LEVELS["F4"])
                out["modal_t10"] = {"status": PASS if modal["f1_modal_Hz"] >= limits["f_min"] else FAIL, **modal}
                if out["modal_t10"]["status"] == FAIL:
                    out["status"] = FAIL
            except LabError as err:
                kind = {"TIMEOUT": "MODAL_TIMEOUT"}.get(failure_outcome(err.code), "MODAL_SOLVER_FAILED")
                out["modal_t10"] = {"status": kind, "error": str(err)}
                out["status"] = UNVERIFIED if out["status"] == PASS else out["status"]
        return out


def certify(exe, base, ids, design, workdir, tag, *, compute="auto", gpu_slots=None,
            timeout=180, initial=.01, relative_tolerance=.03, buckling_min=None,
            limits=None, deadline=None, require_t10_modal=False, solid="policy", regions=True, store=None, budget=None,
            local="never", local_runner=None, local_workers=2):
    """Evidence chain for one candidate; invoked for a few finalists only. No optimizer runs here.

    The family policy (policy.py) decides which gates are required. ``solid`` is "policy" (the box requires the T10 comparison, open sections
    use the solid selectively), "always" (run it now, e.g. for the selected final candidate) or "never".

    ``store`` (store.StudyCache) makes every evidence study resumable: a completed study is reused, a study that ended TIMEOUT is reused only for a budget
    that is not larger. ``budget`` (budget.Budget) decides the time granted to each study before it starts (tiers, cost model, extension, refusal) and
    records the decision; without it every study gets ``timeout``. ``tag`` identifies the candidate in both.

    ``local``: "never" (default; the zones stay UNVERIFIED and the best state is GLOBAL_PASS_LOCAL_UNVERIFIED) or "always": the support zone and the
    load-introduction zone, both load cases, are run through ``local_stress.run_zone`` (or ``local_runner(zone, case)``, a test hook) and decide
    between GLOBAL_PASS_LOCAL_UNVERIFIED, COMPLETE_PASS and INFEASIBLE."""
    if local not in ("never", "always"):
        raise ValueError("local must be 'never' or 'always'")
    limits = limits or {"delta_max": P.DELTA_MAX_M, "f_min": P.F1_MIN_HZ, "sigma_allow": P.SIGMA_ALLOW}
    minimum = P.BUCKLING_FACTOR_MIN if buckling_min is None else buckling_min
    if minimum <= 0 or not math.isfinite(minimum):
        raise ValueError("positive finite required buckling factor")
    family = P.FAMILIES.get(ids.get("family")) if ids else None
    policy = POL.policy_for(ids["family"]) if ids and ids.get("family") else POL.BOX
    if solid not in ("policy", "always", "never"):
        raise ValueError("solid must be 'policy', 'always' or 'never'")
    run_solid = solid == "always" or (solid == "policy" and policy.t10 == POL.REQUIRED)
    gates, records, plan, reported = {}, {}, [], {}
    if family is not None and design:
        margins = family.geometry_checks(design)
        gates["geometry"] = gate(PASS if all(margin >= 0 for _, margin in margins) else FAIL, margins=dict(margins))
    reg = P.certified_regions(design or {"W": 40.0, "H": 30.0})

    cached_studies, plans = [], []

    def run(key, metric, lateral=False, levels=3, start=None, **kw):
        if deadline is not None and time.monotonic() >= deadline:
            raise TimeoutError
        kind = B.BUCKLING if metric == "buckling" else B.MODAL if metric == "frequency" else B.STATIC
        plan, granted = None, timeout
        if budget is not None and ids and ids.get("family"):
            plan = budget.plan(tag, ids["family"], design, kind, key, remaining_s=None if deadline is None else deadline - time.monotonic())
            plans.append(plan)
            if plan["decision"] == B.REFUSED:
                if plan["reason"].startswith("CAMPAIGN_TIME_BUDGET"):
                    raise TimeoutError
                records[key] = {"ok": False, "outcome": B.BUDGET_EXCEEDED, "error": plan["reason"], "budget": plan, "tag": f"{tag}-{key}", "metric": metric}
                budget.finish(plan, 0.0, "REFUSED")
                return records[key]
            if plan["decision"] == B.SKIPPED:
                records[key] = {"ok": False, "outcome": B.NOT_RUN, "error": plan["reason"], "budget": plan, "tag": f"{tag}-{key}", "metric": metric}
                budget.finish(plan, 0.0, "SKIPPED")
                return records[key]
            granted = plan["granted_s"]
        cache_key = None
        if store is not None:
            cache_key = store.key(family=(ids or {}).get("family"), design={n: P.fmt_mm(v) for n, v in sorted((design or {}).items())}, metric=metric, lateral=lateral,
                                  levels=levels, initial=start or initial, relative_tolerance=relative_tolerance, compute=compute,
                                  extra=dict(sorted(kw.items())))
            hit = store.get(cache_key, budget_s=granted)
            if hit is not None:
                records[key] = hit
                cached_studies.append(key)
                if plan is not None:
                    budget.finish(dict(plan, decision="CACHED"), hit.get("cached_seconds") or 0.0, "TIMEOUT" if not hit.get("ok") else "COMPLETED")
                return hit
        began = time.monotonic()
        records[key] = evidence.run_study(exe, base, ids, design, metric, workdir, f"{tag}-{key}", initial=start or initial,
                                         levels=levels, ratio=2, relative_tolerance=relative_tolerance, timeout=granted,
                                         compute=compute, gpu_slots=gpu_slots, idealization=2, lateral=lateral,
                                         deadline=deadline, **kw)
        seconds = time.monotonic() - began
        record = records[key]
        if store is not None:
            store.put(cache_key, record, budget_s=granted, seconds=seconds)
        if plan is not None:
            status = (record.get("evidence", {}).get("mode_tracking") or {}).get("status") if record.get("ok") else None
            budget.finish(plan, seconds, "COMPLETED" if record.get("ok") else record.get("outcome", "SOLVER_FAILED"), mode_status=status)
        return record

    EXECUTION = ("TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID")

    def stop():
        """An execution failure leaves the chain unestablished: do not spend more solves on it."""
        if any(g["status"] in EXECUTION for g in gates.values()):
            if not plan:
                plan.append("remaining studies skipped after an execution failure")
            return True
        return False

    try:
        # Cheap, decisive gates first; an established physical violation stops the expensive buckling studies.
        for case, lateral in (("vertical", False), ("lateral", True)):
            if stop():
                break
            run("section_" + case, "section_displacement", lateral, region=reg["section"])
            if failed(records["section_" + case]):
                gates["displacement_" + case] = execution_gate(records["section_" + case])
            elif lateral:
                # The design requirement bounds the vertical tip deflection only; the lateral one is reported.
                reported["displacement_lateral_m"] = abs(levels_of(records["section_" + case])[-1]["value"])
            else:
                gates["displacement_vertical"] = numeric_gate(records["section_" + case], limits["delta_max"], True, magnitude=True)
            run("nominal_" + case, "stress_region", lateral, region=reg["free_field"], axis=0, statistic=3)
            gates["stress_nominal_support_" + case] = execution_gate(records["nominal_" + case]) if failed(records["nominal_" + case]) \
                else stress_gate(records["nominal_" + case], limits["sigma_allow"], nominal_shear(ids.get("family"), design, lateral) if design else 0.0)
            run("band_" + case, "stress_region", lateral, region=reg["support_band"], axis=0, statistic=1)   # reported
            run("peak_" + case, "von_mises", lateral)   # reported: global raw peak with status and origin, never certified
            run("energy_" + case, "energy", lateral)    # reported: global compliance measure, includes local effects
        if not stop():
            run("modal", "frequency")
            gates["modal"] = execution_gate(records["modal"], modal=True) if failed(records["modal"]) \
                else mode_gate(records["modal"], limits["f_min"])
        if stop():
            pass
        elif any(g["status"] == FAIL for g in gates.values()):
            plan.append("buckling studies skipped after an established physical violation")
        else:
            for case, lateral in (("vertical", False), ("lateral", True)):
                if stop():
                    break
                # Four levels ending at ~1/20 of the narrowest plate: a mesh too coarse to represent a local wall
                # mode is trimmed by the mode tracker and the remaining chain still has three correlated members.
                start, count, _ = P.buckling_ladder(design)
                run("buckling_" + case, "buckling", lateral, levels=count, start=start)
                gates["buckling_" + case] = execution_gate(records["buckling_" + case]) if failed(records["buckling_" + case]) \
                    else mode_gate(records["buckling_" + case], minimum)
    except TimeoutError:
        gates["campaign_budget"] = gate("TIMEOUT", detail="CAMPAIGN_TIME_BUDGET")
    except LabError as err:
        gates["execution"] = gate(failure_outcome(err.code), detail=str(err))
    peaks = {}
    for key, record in records.items():
        if key.startswith("peak_") and record.get("ok"):
            stress = record["evidence"].get("stress_evidence", {})
            peaks[key] = {"raw_peak_status": stress.get("status"), "origin": stress.get("peak_origin"),
                          "levels_Pa": [level.get("raw_peak_Pa") for level in levels_of(record)], "certified": False}
    for key, record in records.items():
        if key.startswith("band_") and record.get("ok"):
            reported["support_band_mean_Pa_" + key[5:]] = [level.get("value") for level in levels_of(record)]
    output = {"verified": False, "gates": gates, "evidence": summarize(records), "plan": plan, "reported": reported,
              "family_policy": {"family": policy.key, "beam_role": policy.beam_role, "screening": policy.screening_level, "solid": policy.t10,
                                "required_gates": list(policy.required_gates), "beam_limitations": list(policy.beam_limitations)},
              "buckling_required_factor": minimum,
              "buckling_scope": "perfect geometry linear eigenvalue factor; not collapse strength",
              "load_introduction": "uniform traction on the shear-carrying walls; the zone within one section depth of the tip is NOT certified",
              "local_hotspots": peaks}
    outcome, reason = overall(gates)
    required = tuple(name for name in policy.required_gates if name not in ("geometry", "t10"))

    def view(*names):
        return all(gates.get(name, {}).get("status") == PASS for name in names)
    output["verdict"] = {"shell_displacement": view("displacement_vertical"),
                         "shell_stress": view("stress_nominal_support_vertical", "stress_nominal_support_lateral"),
                         "modal": view("modal"), "buckling": view("buckling_vertical", "buckling_lateral"), "t10": False}
    output["bounds"] = {key: g.get("conservative") for key, g in gates.items() if "conservative" in g}
    if outcome == GLOBAL_PASS and all(name in gates for name in required):
        if run_solid:
            try:
                gates["t10"] = t10_gate(exe, base, ids, design, timeout, compute, gpu_slots, deadline, limits, require_t10_modal,
                                       workdir=workdir, tag=tag)
            except LabError as err:
                gates["t10"] = gate(failure_outcome(err.code), detail=str(err))
            outcome, reason = overall(gates)
            output["verdict"]["t10"] = gates["t10"]["status"] == PASS
        else:
            gates["t10"] = gate("NOT_REQUIRED", reason=f"policy {policy.key}: the solid is used selectively (final candidate, local 3D verification, model calibration)")
            output["verdict"]["t10"] = True
        beam_hz = gates["t10"].get("frequency_cross_check", {}).get("beam_modal_Hz")
        shell_hz = gates.get("modal", {}).get("fine")
        if beam_hz and shell_hz:
            output["frequency_cross_check"] = {"beam_modal_Hz": beam_hz, "tracked_shell_Hz": shell_hz,
                                               "relative_difference": shell_hz / beam_hz - 1, "reported_not_gated": True}
    elif outcome == GLOBAL_PASS:
        outcome, reason = "UNVERIFIED", "INCOMPLETE_GATE_RECORD"
    output["verified"] = outcome == GLOBAL_PASS and all(output["verdict"].values())
    output["outcome"] = outcome
    output["reason"] = "ALL_EXPLICIT_GATES_PASSED" if output["verified"] else reason
    if "campaign_budget" in gates:
        output["reason"] = "CAMPAIGN_TIME_BUDGET"
    if reason.startswith("buckling") and outcome == "INFEASIBLE":
        output["reason"] = "BUCKLING_GATE_FAILED"
    elif reason.startswith("buckling") and outcome == "UNVERIFIED":
        output["reason"] = "BUCKLING_BUDGET_EXCEEDED" if gates.get(reason, {}).get("detail") == B.BUDGET_EXCEEDED else "BUCKLING_UNVERIFIED"
    if regions and gates.get("displacement_vertical") and not stop():
        try:
            output["regions"] = region_report(exe, base, ids, design, compute=compute, timeout=timeout, deadline=deadline, workdir=workdir, tag=tag)
        except LabError as err:
            output["regions"] = {"error": str(err)}
    output["open_gates"] = status_summary(gates)
    output["budget"] = {"plans": plans, "decisions": budget.for_candidate(tag) if budget is not None else [], "cached_studies": cached_studies}
    import local_stress as LS
    from local_verification import certificate
    global_status = PASS if output["verified"] else FAIL if output["outcome"] == "INFEASIBLE" else UNVERIFIED
    zones = None
    if local == "always":
        runner = local_runner or (lambda zone, case: LS.run_zone(exe, base, ids, design, case, zone, workdir, tag=tag, compute=compute, deadline=deadline, gpu_slots=gpu_slots))
        zones = LS.local_gates(runner, workers=local_workers)
    output["local"] = {"mode": local, "policy": LS.POLICY["name"], "policy_hash": LS.policy_hash(), "limit_Pa": LS.allowable(),
                       "zones": zones if zones is not None else "NOT_RUN: the local gate was not requested (local='never'); the zones are UNVERIFIED"}
    support_status = zones["support_zone"]["status"] if zones else UNVERIFIED
    load_status = zones["load_introduction"]["status"] if zones else UNVERIFIED
    output["engineering_certificate"] = certificate(global_status, support_status, load_status)
    output["design_status"] = output["engineering_certificate"]["status"]
    output["complete_verified"] = output["engineering_certificate"]["complete_verified"]
    if output["outcome"] in EXECUTION:
        output["execution_outcome"] = output["outcome"]        # censored evidence: the design is UNVERIFIED, the run did not conclude
    output["certification_scope"] = ("global chain on the nominal design" + (" and the local zones (support, load introduction) by linearized stress through the wall thickness"
                                     if zones else "; the local zones were not run") + "; see idealizations")
    output["idealizations"] = LS.POLICY["idealizations"]
    output["robustness"] = {"status": "ROBUST_NOT_ASSESSED", "scope": "robustness is a separate attribute of the GLOBAL level, assessed by the campaign robust stage; it is not part of this certificate"}
    output["explanation"] = explain(output)
    return output
