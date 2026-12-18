"""Robustness statement of a design under tolerance and material scatter (Phase 21). Standard library only.

What the Monte Carlo of a campaign can and cannot say. The sample has two parts of very different cost and kind:

  geometry     N finite-element evaluations (F2) of the design with its dimensions perturbed within the manufacturing tolerance. These are the only
               independent physical experiments; N is small (tens).
  scale        Young's modulus E, density rho and the load P scale the linear response EXACTLY (deflection ~ P/E, stress ~ P, frequency ~ sqrt(E/rho)),
               so for each geometry the conditional probability of meeting every limit is computed from model draws that cost nothing. They are NOT
               independent experiments and are never counted in N.

Reported (``assess``), in this order of strength:
  1. ``geometry``      how many of the N evaluated geometries meet every limit at nominal E, rho, P, and the one-sided Clopper-Pearson lower bound of that
                       fraction. With zero failures in 40 samples the 95 % bound is 0.928: a reliability of 0.99 cannot be demonstrated by 40 experiments (it
                       needs about 299), and no larger claim is made.
  2. ``worst_margin``  the smallest sampled margin of each limit (negative = violated).
  3. ``model``         the mean conditional pass probability over the geometries: an ESTIMATE under the stated scatter model, labelled as such.
``ROBUST_DEMONSTRATED`` has exactly this meaning: the lower bound of the geometry pass fraction is at least ``demonstrable`` (0.90) AND the model estimate at least ``target`` (0.99).
It does not mean that a reliability of 0.99 was demonstrated.
The statuses (Phase 23E) are ROBUST_DEMONSTRATED, ROBUST_FAILED (a sampled geometry violates a limit at nominal E, rho, P, or the model estimate is below the
target) and ROBUST_NOT_ASSESSED (no geometry could be evaluated, or the sample is too small for the bound without any evidence of failure). Robustness is an attribute of the
GLOBAL level of the nominal-design certificate, separate from its state: the local zones are not re-verified on the sampled geometries.
Numerical failures of a sample (solver failure, timeout, invalid model) are counted separately from physical failures. They are never silently dropped and never
silently counted as violations: the lower bounds count them as failures, the upper bounds count them as passes, and the statement says which.

The F2 responses are used as RATIOS to the nominal F2 response and multiply the certified nominal bound (``anchor``): the absolute level of the statement is
the certified one, F2 only describes how the response changes with the tolerance.
"""
import math
import statistics


DEFINITION = ("ROBUST_DEMONSTRATED: of N geometries sampled within the manufacturing tolerance and evaluated at F2 as ratios to the nominal response times the certified bounds, the one-sided 95 % "
              "Clopper-Pearson lower bound of the fraction meeting every limit at nominal E, density and load is at least 0.90 (with N = 40 this requires 40 of 40: 39 of 40 gives 0.89) "
              "AND the model estimate over the stated E/density/load scatter is at least 0.99. It is not a demonstrated reliability of 0.99.")


def binomial_tail_ge(n, k, p):
    """P(X >= k) for X ~ Binomial(n, p)."""
    return sum(math.comb(n, i) * p ** i * (1 - p) ** (n - i) for i in range(k, n + 1))


def clopper_pearson_lower(successes, n, confidence=0.95):
    """One-sided lower confidence bound of a success probability: the p for which P(X >= successes | n, p) = 1 - confidence."""
    if n <= 0 or successes <= 0:
        return 0.0
    alpha = 1 - confidence
    lo, hi = 0.0, 1.0
    for _ in range(80):
        mid = (lo + hi) / 2
        if binomial_tail_ge(n, successes, mid) > alpha:
            hi = mid
        else:
            lo = mid
    return lo


def clopper_pearson_upper(successes, n, confidence=0.95):
    if n <= 0:
        return 1.0
    if successes >= n:
        return 1.0
    return 1.0 - clopper_pearson_lower(n - successes, n, confidence)


def quantile(values, q):
    v = sorted(values)
    if not v:
        return float("nan")
    k = (len(v) - 1) * q
    lo, hi = int(math.floor(k)), int(math.ceil(k))
    return v[lo] + (v[hi] - v[lo]) * (k - lo)


def margins(disp, f1, stress_v, stress_l, limits):
    """Relative margins of the limits (>= 0 satisfied): deflection, frequency, stress for both load cases."""
    return {"deflection": (limits["delta_max"] - disp) / limits["delta_max"], "frequency": (f1 - limits["f_min"]) / limits["f_min"],
            "stress_vertical": (limits["sigma_allow"] - stress_v) / limits["sigma_allow"], "stress_lateral": (limits["sigma_allow"] - stress_l) / limits["sigma_allow"]}


def responses(sample, nominal, anchor, frequency_of):
    """Responses of one geometry sample at nominal scale: the certified anchor times the F2 ratio to the nominal F2 response.
    Without an anchor the F2 values themselves are used (ratio 1 to themselves)."""
    ratio = {"disp": abs(sample["disp_z_m"]) / abs(nominal["disp_z_m"]), "f1": frequency_of(sample) / frequency_of(nominal),
             "stress_v": sample["nominal_stress_z_Pa"] / nominal["nominal_stress_z_Pa"], "stress_l": sample["nominal_stress_y_Pa"] / nominal["nominal_stress_y_Pa"]}
    base = anchor or {"disp": abs(nominal["disp_z_m"]), "f1": frequency_of(nominal), "stress_v": nominal["nominal_stress_z_Pa"], "stress_l": nominal["nominal_stress_y_Pa"]}
    return {name: base[name] * ratio[name] for name in ratio}


def assess(records, nominal, limits, rng, *, anchor=None, frequency_of, n_scale=100, scale_cv=None, confidence=0.95, target=0.99, demonstrable=0.90):
    """Aggregate the geometry sample. ``records``: one dict per attempted geometry, ``{"ok": True, "metrics": ...}`` or ``{"ok": False, "outcome": ...}``."""
    scale_cv = scale_cv or {"E": 0.03, "rho": 0.01, "load": 0.05}
    rows, numerical, population = [], [], []
    for index, rec in enumerate(records):
        if not rec["ok"]:
            numerical.append({"sample": index, "outcome": rec.get("outcome", "SOLVER_FAILED"), "error": rec.get("error")})
            continue
        r = responses(rec["metrics"], nominal, anchor, frequency_of)
        nominal_margins = margins(r["disp"], r["f1"], r["stress_v"], r["stress_l"], limits)
        passed = [0]
        for _ in range(n_scale):
            e = max(0.8, rng.gauss(1, scale_cv["E"]))
            rho = max(0.9, rng.gauss(1, scale_cv["rho"]))
            load = max(0.8, rng.gauss(1, scale_cv["load"]))
            disp, f1, sv, sl = r["disp"] * load / e, r["f1"] * math.sqrt(e / rho), r["stress_v"] * load, r["stress_l"] * load
            population.append((disp, f1, sv, sl))
            passed[0] += all(v >= 0 for v in margins(disp, f1, sv, sl, limits).values())
        rows.append({"sample": index, "nominal_scale_pass": all(v >= 0 for v in nominal_margins.values()), "margins": nominal_margins, "conditional_pass": passed[0] / n_scale,
                     "responses": r})
    n_ok, n_num = len(rows), len(numerical)
    n_all = n_ok + n_num
    physical_fail = sum(1 for r in rows if not r["nominal_scale_pass"])
    passes = n_ok - physical_fail
    worst = {name: min((r["margins"][name] for r in rows), default=None) for name in ("deflection", "frequency", "stress_vertical", "stress_lateral")}
    model = [r["conditional_pass"] for r in rows]
    out = {"geometry_samples": n_all, "evaluated": n_ok, "numerical_failures": n_num, "numerical_failure_list": numerical, "physical_failures": physical_fail,
           "geometry": {"passes": passes, "fraction": passes / n_ok if n_ok else None,
                        "lower_bound_numerical_as_failure": clopper_pearson_lower(passes, n_all, confidence),
                        "upper_bound_numerical_as_pass": clopper_pearson_upper(passes + n_num, n_all, confidence), "confidence": confidence,
                        "samples_needed_for_target_at_zero_failures": math.ceil(math.log(1 - confidence) / math.log(target))},
           "worst_margin": worst,
           "model": {"estimate": statistics.fmean(model) if model else None,
                     "estimate_numerical_as_failure": sum(model) / n_all if n_all else None,
                     "estimate_numerical_as_pass": (sum(model) + n_num) / n_all if n_all else None,
                     "n_scale_draws_per_geometry": n_scale, "scatter": scale_cv,
                     "note": "model estimate under the stated E/rho/load scatter; the scale draws are not independent experiments"},
           "target": target, "demonstrable_geometry_bound": demonstrable}
    lower = out["geometry"]["lower_bound_numerical_as_failure"]
    out["demonstrated"] = bool(n_ok and lower >= demonstrable and out["model"]["estimate_numerical_as_failure"] >= target)
    if not n_ok:
        out["status"] = "ROBUST_NOT_ASSESSED"
    elif out["demonstrated"]:
        out["status"] = "ROBUST_DEMONSTRATED"
    elif physical_fail or out["model"]["estimate"] < target:
        out["status"] = "ROBUST_FAILED"               # evidence of failure: a violating geometry, or a scatter model below the target
    else:
        out["status"] = "ROBUST_NOT_ASSESSED"         # no failure seen, but the bound (sample size) or numerical failures leave it undemonstrated
    out["statement"] = (
        f"{passes} of {n_ok} evaluated geometries meet every limit at nominal E, density and load"
        f"{f' ({n_num} further samples failed numerically and are counted as failures in the bound)' if n_num else ''}; "
        f"one-sided {confidence:.0%} lower bound of the geometry pass fraction {lower:.3f} (a bound of {target} would need {out['geometry']['samples_needed_for_target_at_zero_failures']} "
        f"independent samples with no failure); smallest sampled margin {min((v for v in worst.values() if v is not None), default=float('nan')):.3f}; "
        f"model estimate of the reliability under the stated E/density/load scatter {out['model']['estimate']:.4f}" if n_ok else "no geometry sample could be evaluated")
    if population:
        def stats(index):
            v = [p[index] for p in population]
            return {"mean": statistics.fmean(v), "std": statistics.pstdev(v), "p05": quantile(v, .05), "p95": quantile(v, .95)}
        out["stats"] = {"disp": stats(0), "f1": stats(1), "stress_vertical": stats(2), "stress_lateral": stats(3)}
        geom_disp = [r["responses"]["disp"] for r in rows]
        geom_f1 = [r["responses"]["f1"] for r in rows]
        out["geometry_cv"] = {"disp": statistics.pstdev(geom_disp) / statistics.fmean(geom_disp), "f1": statistics.pstdev(geom_f1) / statistics.fmean(geom_f1)}
        out["failure_fraction_model"] = {
            "deflection": sum(p[0] > limits["delta_max"] for p in population) / len(population),
            "frequency": sum(p[1] < limits["f_min"] for p in population) / len(population),
            "stress": sum(max(p[2], p[3]) > limits["sigma_allow"] for p in population) / len(population)}
        out["hist"] = {"disp": [p[0] for p in population[::max(1, len(population) // 400)]], "f1": [p[1] for p in population[::max(1, len(population) // 400)]]}
    out["samples"] = [{k: r[k] for k in ("sample", "nominal_scale_pass", "conditional_pass")} | {"responses": r["responses"]} for r in rows]
    return out
