#!/usr/bin/env python3
"""Out-of-sample validation of the Shell F2 screening bands (Phase 21).

    python3 tools/autodesign/holdout_f2.py design  --out docs/evidence/phase21-holdout-designs.json
    python3 tools/autodesign/holdout_f2.py measure --designs docs/evidence/phase21-holdout-designs.json --out docs/evidence/phase21-holdout.json

The Phase 20 bands (calibration.py) were fitted on a fixed-seed Latin hypercube plus the corners of the design box. This tool measures them on
designs that were NOT used to fit them, in two groups that answer different questions:

  generic       an independent Latin hypercube (another seed) and two strata selected on the F2 result only (never on the reference):
                  near_active   F2 margin of a limit within +-20 %  (where a screening decision is actually taken)
                  thin_light    walls in the lower third of the thickness range (where the optimiser drifts for mass)
                exchangeable with the calibration set, so the conformal guarantee applies: this is the COVERAGE test.
  optimiser     the designs a short NSGA-II on F2 (the real ``Campaign.make_problem`` path, modal frequency included) converges to. The group is
                frozen BEFORE its reference is evaluated and is never fitted: it measures the shift of the distribution toward promising regions,
                which the exchangeability argument does not cover. It is the SHIFT audit.

Reference = shell 2.5 mm, static pair + 3 modes (calibrate_f2.py). Errors are signed, relative: (F2 - REF) / REF.
Buckling is measured on a subset (single lowest-factor solves at the F2 mesh and at 2.5 mm); it was never a rejection criterion.

    python3 tools/autodesign/holdout_f2.py analyze --measure docs/evidence/phase21-holdout.json --out docs/evidence/phase21-holdout-analysis.json

ACCEPTANCE RULES (fixed before the reference of the held-out designs was evaluated; a change of rule after seeing a result is a new test on new designs):
  unit        per family and quantity, on the COARSE regime (F2 mesh larger than the 2.5 mm reference: where F2 differs from the reference at all; with the
              reference mesh the error is exactly 0 and carries no information about the band).
  miss        the F2 error on the PESSIMISTIC side (the side a rejection relies on) exceeds the band by more than MATERIAL (0.5 % of the value: a shift smaller
              than that moves no decision).
  coverage    exact one-sided binomial test of H0 'miss probability <= 0.1' (the nominal rate of the bands) at level 0.05, Holm-adjusted over the quantities
              of the family; the group tested is generic_all (exchangeable with the calibration set). The optimiser group is a SHIFT audit: reported, with the same
              test, but a decision on it needs a second optimiser set with other seeds.
  decision    the quantity that matters in the campaign: of the F2 REJECTIONS (screening.screen with the band), how many are false (the reference does not violate
              the rejected quantity)? The same exact test against 0.1.
"""
import argparse
import hashlib
import itertools
import json
import math
import random
import statistics
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import calibration
import policy as POL
import problem as P
import screening
from bootstrap import bootstrap
from calibrate_f2 import QUANTITIES, buckling_pair, rounded
from campaign import Campaign
from evaluator import DEFAULT_LIMITS
from farm import Farm
from moo import latin_hypercube

SEED_GENERIC = 2101
SEED_OPTIMISER = (2111, 2112)


def key_of(design):
    return ",".join(f"{n}={P.fmt_mm(design[n])}" for n in sorted(design))


def feasible(family, design):
    return all(margin >= 0 for _, margin in family.geometry_checks(design))


def stratum(design):
    """Wall-thickness regime of a design (the walls the optimiser thins for mass)."""
    t = min(design["tw"], design["tf"])
    return "thin" if t < 2.4 else "moderate" if t < 4.2 else "thick"


def f2_metrics(rec):
    m = rec["metrics"]
    return {"disp_v": m["disp_z_m"], "disp_l": m["disp_y_m"], "stress_v": m["nominal_stress_z_Pa"], "stress_l": m["nominal_stress_y_Pa"], "f1": min(m["modal_Hz"]),
            "mass_kg": m["mass_kg"], "mesh_size_m": m["mesh_size_m"], "dofs": m["dofs"], "seconds": m["seconds"]}


def margins(values, limits=DEFAULT_LIMITS):
    """Smallest relative margin of the screened limits (negative = F2 violates)."""
    return min((limits["delta_max"] - values["disp_v"]) / limits["delta_max"],
               (limits["sigma_allow"] - max(values["stress_v"], values["stress_l"])) / limits["sigma_allow"],
               (values["f1"] - limits["f_min"]) / limits["f_min"])


def calibration_keys(path):
    data = json.loads(Path(path).read_text())
    return {key: {key_of(r["design"]) for r in fam["rows"]} for key, fam in data["families"].items()}


def make_farm(exe, key, out, workers, slots, solve_timeout=900):
    family = P.FAMILIES[key]
    ids, base = bootstrap(exe, family, Path(out) / "projects")
    return Farm(exe, family, ids, base, Path(out) / "work", workers=workers, ledger=Path(out) / f"ledger-{key}.jsonl", gpu_slots=slots, solve_timeout=solve_timeout)


def design_sets(args):
    slots = threading.Semaphore(args.gpu_slots)
    known = calibration_keys(args.calibration)
    seeds = tuple(int(x) for x in args.optimiser_seeds.split(","))
    for path in filter(None, args.exclude.split(",")):          # designs of earlier sets are never reused: a confirmation set must be new
        earlier = json.loads(Path(path).read_text())
        for key, fam in earlier["families"].items():
            known[key] |= {key_of(item["design"]) for item in fam["designs"]}
    result = {"scope": "independent designs for the out-of-sample validation of the Shell F2 bands (not used to fit them)", "calibration": args.calibration,
              "seeds": {"generic": None if args.only_optimiser else SEED_GENERIC, "optimiser": list(seeds)}, "excluded_files": args.exclude, "families": {}}
    for key in ("ibeam", "channel"):
        family = P.FAMILIES[key]
        farm = make_farm(args.exe, key, Path(args.work) / "design", args.workers, slots)
        pool = [] if args.only_optimiser else [family.as_dict(x) for x in latin_hypercube(args.pool, family.bounds(), random.Random(SEED_GENERIC))]
        pool = [d for d in pool if feasible(family, d) and key_of(d) not in known[key]]
        records = farm.evaluate_many(pool, "F2", modal=True) if pool else []
        scored = [(d, f2_metrics(r)) for d, r in zip(pool, records) if r["ok"]]
        generic = [{"design": d, "group": "generic", "stratum": stratum(d)} for d, _ in scored[:args.generic]]
        rest = scored[args.generic:]
        # strata chosen on the F2 result only: the reference is not looked at before the set is frozen
        near = [d for d, v in rest if abs(margins(v)) <= 0.20][:args.near_active]
        thin = [d for d, v in rest if stratum(d) == "thin" and not any(d is n for n in near)][:args.thin]
        sets = generic + [{"design": d, "group": "near_active", "stratum": stratum(d)} for d in near] + [{"design": d, "group": "thin_light", "stratum": stratum(d)} for d in thin]
        # optimiser-like designs: a short NSGA-II on F2 through the real campaign problem definition
        optimiser = []
        for seed in seeds:
            campaign = Campaign(Path(args.work) / f"design-nsga-{key}-{seed}", args.exe, workers=args.workers, seed=seed, gpu_concurrency=args.gpu_slots, solve_timeout=900, log=lambda *a: None)
            try:
                popn, archive, _ = campaign.run_nsga(family, "F2", None, 1.0, args.opt_pop, args.opt_gens, [[20.0 + 20.0 * (i % 2) for i in range(4)]][:0] or [], f"holdout{seed}")
                front = campaign.thin(popn, args.opt_per_seed)
                for ind in front:
                    optimiser.append({"design": family.as_dict(ind.x), "group": "optimiser", "stratum": stratum(family.as_dict(ind.x)), "seed": seed,
                                      "f2_mass_kg": ind.f[0], "f2_cv": ind.cv})
                # feasible-looking designs only populate the front; infeasible neighbours matter too: add the least-violating ones of the archive
                tail = sorted((a for a in archive if a.cv > 0 and (a.info or {}).get("numerically_valid", True)), key=lambda a: a.cv)[:args.opt_per_seed // 2]
                for ind in tail:
                    optimiser.append({"design": family.as_dict(ind.x), "group": "optimiser", "stratum": stratum(family.as_dict(ind.x)), "seed": seed,
                                      "f2_mass_kg": ind.f[0], "f2_cv": ind.cv})
            finally:
                campaign.close()
        seen, unique = set(known[key]), []
        for item in sets + optimiser:
            k = key_of(item["design"])
            if k in seen:
                continue
            seen.add(k)
            unique.append(item)
        farm.close()
        result["families"][key] = {"designs": unique, "counts": {g: sum(1 for u in unique if u["group"] == g) for g in ("generic", "near_active", "thin_light", "optimiser")}}
        print(key, result["families"][key]["counts"], flush=True)
    result["fingerprint"] = hashlib.sha256(json.dumps(result["families"], sort_keys=True).encode()).hexdigest()[:16]
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(rounded(result), indent=1) + "\n")


def exact_tail(n, misses, p):
    """P(X >= misses) for X ~ Binomial(n, p): the exact one-sided tail used to judge the number of band misses."""
    return sum(math.comb(n, k) * p ** k * (1 - p) ** (n - k) for k in range(misses, n + 1))


def coverage(errors, band, worse):
    """Coverage of the PESSIMISM band (the side that decides rejections) and of the OPTIMISM band on held-out signed errors."""
    if not errors:
        return None
    pess = band.get("pessimism")
    opt = band.get("optimism")
    toward_worse = [max(0.0, e if worse == "higher" else -e) for e in errors]
    toward_better = [max(0.0, -e if worse == "higher" else e) for e in errors]
    pess_miss = None if pess is None else sum(1 for v in toward_worse if v > pess + 1e-15)
    opt_miss = None if opt is None else sum(1 for v in toward_better if v > opt + 1e-15)
    n = len(errors)
    return {"n": n, "pessimism_band": pess, "optimism_band": opt,
            "pessimism_misses": pess_miss, "pessimism_coverage": None if pess_miss is None else 1 - pess_miss / n,
            "pessimism_max_miss": None if pess is None else max(0.0, max(toward_worse) - pess),
            "pessimism_binomial_tail": None if pess_miss is None else exact_tail(n, pess_miss, 0.1),
            "optimism_misses": opt_miss, "optimism_coverage": None if opt_miss is None else 1 - opt_miss / n,
            "optimism_max_miss": None if opt is None else max(0.0, max(toward_better) - opt),
            "optimism_binomial_tail": None if opt_miss is None else exact_tail(n, opt_miss, 0.1),
            "signed_mean": statistics.fmean(errors), "signed_median": statistics.median(errors), "signed_min": min(errors), "signed_max": max(errors),
            "abs_mean": statistics.fmean(abs(e) for e in errors), "abs_max": max(abs(e) for e in errors)}


def summarize(rows, bands):
    """Per group and quantity: errors against the frozen Phase 20 bands."""
    groups = {}
    for group in sorted({r["group"] for r in rows}) + ["generic_all", "all"]:
        if group == "generic_all":
            sel = [r for r in rows if r["group"] in ("generic", "near_active", "thin_light")]
        elif group == "all":
            sel = list(rows)
        else:
            sel = [r for r in rows if r["group"] == group]
        out = {}
        for q in QUANTITIES:
            errors = [(r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in sel if "F2" in r and "REF" in r]
            out[q] = coverage(errors, bands[q], calibration.WORSE[q])
        groups[group] = out
    return groups


def measure(args):
    slots = threading.Semaphore(args.gpu_slots)
    designs = json.loads(Path(args.designs).read_text())
    bands = screening.load_bands(args.calibration_bands)
    result = {"scope": "Phase 20 F2 bands against designs they were not fitted on", "designs_file": args.designs, "fingerprint": designs.get("fingerprint"),
              "bands_file": args.calibration_bands, "reference": "shell 2.5 mm, static pair + 3 modes", "families": {}}
    started = time.monotonic()
    for key in ("ibeam", "channel"):
        items = designs["families"][key]["designs"]
        farm = make_farm(args.exe, key, Path(args.work) / "measure", args.workers, slots)
        ds = [it["design"] for it in items]
        f2 = farm.evaluate_many(ds, "F2", modal=True)
        ref = farm.evaluate_many(ds, "REF", modal=True)
        rows = []
        for item, a, b in zip(items, f2, ref):
            row = dict(item)
            if a["ok"] and b["ok"]:
                row["F2"], row["REF"] = f2_metrics(a), f2_metrics(b)
            else:
                row["error"] = f"F2 {a.get('outcome')} / REF {b.get('outcome')}"
            rows.append(row)
        done = [r for r in rows if "error" not in r]
        buck_rows = []
        if args.buckling:
            half = max(1, args.buckling // 2)           # half of the subset from the exchangeable designs, half from the optimiser-like ones
            subset = [r for r in done if r["group"] == "generic"][:half] + [r for r in done if r["group"] == "optimiser"][:args.buckling - half]
            ids, base = bootstrap(args.exe, P.FAMILIES[key], Path(args.work) / "buckling" / key)
            with ThreadPoolExecutor(max_workers=args.workers) as pool:
                buck_rows = list(pool.map(lambda item: buckling_pair(args.exe, base, ids, item[1]["design"], slots, "auto", Path(args.work) / "buckling" / key / "copies", f"b{item[0]}"), enumerate(subset)))
            for r, b in zip(subset, buck_rows):
                b["group"] = r["group"]
        errors = {"generic": [], "optimiser": []}
        for b in buck_rows:
            if "error" in b:
                continue
            for case in ("vertical", "lateral"):
                errors[b["group"]].append((b["F2"][case] - b["REF"][case]) / b["REF"][case])
        result["families"][key] = {"evaluated": len(done), "failed": len(rows) - len(done), "rows": rows, "bands": {q: {k: v for k, v in b.items() if k in ("n", "pessimism", "optimism")} for q, b in bands[key].items()},
                                   "coverage": summarize(done, bands[key]),
                                   "buckling": {"note": "single lowest-factor solves, F2 mesh against 2.5 mm; measured, never used to reject", "rows": buck_rows,
                                                "signed_relative_error_F2_minus_REF": errors}}
        farm.close()
        print(key, "evaluated", len(done), "failed", len(rows) - len(done), flush=True)
    result["wall_seconds"] = time.monotonic() - started
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(rounded(result), indent=1) + "\n")


MATERIAL = 0.005


def regime(row):
    return "identical" if abs(row["F2"]["mesh_size_m"] - 2.5e-3) < 1e-9 else "coarse"


def size_class(row):
    mm = row["F2"]["mesh_size_m"] * 1e3
    return "2.5" if mm <= 2.5 + 1e-9 else "2.5-5" if mm <= 5 else "5-8" if mm <= 8 else "8-10"


def pessimistic_error(row, q):
    error = (row["F2"][q] - row["REF"][q]) / row["REF"][q]
    return error if calibration.WORSE[q] == "higher" else -error


def holm(pvalues):
    """Holm step-down adjusted p-values (family-wise level control over the quantities)."""
    order = sorted(range(len(pvalues)), key=lambda i: pvalues[i])
    adjusted, running = [None] * len(pvalues), 0.0
    for rank, i in enumerate(order):
        running = max(running, min(1.0, (len(pvalues) - rank) * pvalues[i]))
        adjusted[i] = running
    return adjusted


def analyze_family(key, rows, bands, limits, domain):
    done = [r for r in rows if "F2" in r]
    out = {"n": len(done), "regimes": {g: sum(1 for r in done if regime(r) == g) for g in ("identical", "coarse")}, "groups": {}}
    sets = {"generic_all": [r for r in done if r["group"] in ("generic", "near_active", "thin_light")], "generic": [r for r in done if r["group"] == "generic"],
            "near_active": [r for r in done if r["group"] == "near_active"], "thin_light": [r for r in done if r["group"] == "thin_light"],
            "optimiser": [r for r in done if r["group"] == "optimiser"], "all": done}
    for name, sel in sets.items():
        coarse = [r for r in sel if regime(r) == "coarse"]
        table, tails = {}, []
        for q in QUANTITIES:
            band = bands[q]
            pess = band.get("pessimism") or 0.0
            excess = [pessimistic_error(r, q) - pess for r in coarse]
            misses = sum(1 for e in excess if e > MATERIAL)
            strict = sum(1 for e in excess if e > 1e-9)
            n = len(coarse)
            tail = exact_tail(n, misses, 0.1) if n else 1.0
            tails.append(tail)
            errors = [(r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in coarse]
            table[q] = {"n": n, "pessimism_band": pess, "misses_material": misses, "misses_strict": strict, "coverage": 1 - misses / n if n else None,
                        "coverage_strict": 1 - strict / n if n else None, "binomial_tail": tail,
                        "max_excess_over_band": max(excess) if excess else None, "signed_mean": statistics.fmean(errors) if errors else None,
                        "signed_median": statistics.median(errors) if errors else None, "signed_min": min(errors) if errors else None, "signed_max": max(errors) if errors else None,
                        "abs_mean": statistics.fmean(abs(e) for e in errors) if errors else None, "abs_max": max(abs(e) for e in errors) if errors else None,
                        "optimism_band": band.get("optimism"),
                        "optimism_misses": sum(1 for r in coarse if -pessimistic_error(r, q) > (band.get("optimism") or 0.0) + MATERIAL),
                        "optimism_misses_strict": sum(1 for r in coarse if -pessimistic_error(r, q) > (band.get("optimism") or 0.0) + 1e-9),
                        "optimism_max_excess": max((-pessimistic_error(r, q) - (band.get("optimism") or 0.0) for r in coarse), default=None)}
        for q, adj in zip(QUANTITIES, holm(tails)):
            table[q]["holm_adjusted_tail"] = adj
            table[q]["coverage_rejected"] = adj < 0.05
        # decisions: screening with the Phase 20 band on the F2 values, truth from the reference values
        rejects = []
        for r in sel:
            f2m = {"disp_z_m": r["F2"]["disp_v"], "nominal_stress_z_Pa": r["F2"]["stress_v"], "nominal_stress_y_Pa": r["F2"]["stress_l"], "f1_modal_Hz": r["F2"]["f1"]}
            refm = {"disp_z_m": r["REF"]["disp_v"], "nominal_stress_z_Pa": r["REF"]["stress_v"], "nominal_stress_y_Pa": r["REF"]["stress_l"], "f1_modal_Hz": r["REF"]["f1"]}
            decision = screening.screen(f2m, key, r["design"], limits, bands, domain=domain)
            if decision["decision"] == screening.REJECT:
                truth = {n: (v > l if up else v < l) for n, v, l, up in screening.screened_quantities(refm, key, r["design"], limits)}
                names = [x["quantity"] for x in decision["reasons"]]
                rejects.append({"group": r["group"], "regime": regime(r), "quantities": names, "false_rejection": not any(truth.get(n) for n in names)})
        false = sum(1 for x in rejects if x["false_rejection"])
        table["_decisions"] = {"rejections": len(rejects), "false_rejections": false, "binomial_tail": exact_tail(len(rejects), false, 0.1) if rejects else 1.0}
        out["groups"][name] = table
    by_class = {}
    for cls in ("2.5", "2.5-5", "5-8", "8-10"):
        sel = [r for r in done if size_class(r) == cls]
        by_class[cls] = {"n": len(sel), **{q: {"signed_min": min(((r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in sel), default=None),
                                               "signed_max": max(((r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in sel), default=None)} for q in QUANTITIES}}
    out["by_F2_mesh_size_mm"] = by_class
    return out


def analyze(args):
    data = json.loads(Path(args.measure).read_text())
    limits = DEFAULT_LIMITS
    calib = screening.load_calibration(args.calibration_bands)
    result = {"scope": "Phase 20 F2 bands on designs they were not fitted on: coverage and decisions", "material_excess": MATERIAL, "alpha": 0.1, "level": 0.05,
              "measure": args.measure, "fingerprint": data.get("fingerprint"), "families": {}}
    for key, fam in data["families"].items():
        result["families"][key] = analyze_family(key, fam["rows"], calib[key]["bands"], limits, calib[key]["domain"])
    Path(args.out).write_text(json.dumps(rounded(result), indent=1) + "\n")
    for key, fam in result["families"].items():
        print(key, "n", fam["n"], fam["regimes"])
        for name in ("generic_all", "near_active", "optimiser"):
            g = fam["groups"][name]
            print(f"  {name:12s}", " ".join(f"{q}:{g[q]['misses_material']}/{g[q]['n']}(p={g[q]['holm_adjusted_tail']:.2f})" for q in QUANTITIES), "| decisions", g["_decisions"])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=__import__("argparse").RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="cmd", required=True)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--exe", default="build/cuda/labctl")
    common.add_argument("--work", default="tmp/phase21/holdout")
    common.add_argument("--workers", type=int, default=8)
    common.add_argument("--gpu-slots", type=int, default=2)
    common.add_argument("--calibration", default=str(screening.PHASE20_CALIBRATION), help="the evidence file whose rows define the calibration designs (excluded from the held-out sets)")
    d = sub.add_parser("design", parents=[common])
    d.add_argument("--out", required=True)
    d.add_argument("--pool", type=int, default=400, help="independent Latin hypercube designs screened by F2 for the strata")
    d.add_argument("--generic", type=int, default=60)
    d.add_argument("--near-active", type=int, default=30)
    d.add_argument("--thin", type=int, default=30)
    d.add_argument("--opt-pop", type=int, default=16)
    d.add_argument("--opt-gens", type=int, default=6)
    d.add_argument("--opt-per-seed", type=int, default=16)
    d.add_argument("--optimiser-seeds", default=",".join(str(x) for x in SEED_OPTIMISER))
    d.add_argument("--only-optimiser", action="store_true", help="only the optimiser-like group (a confirmation set with new seeds)")
    d.add_argument("--exclude", default="", help="comma-separated earlier design files whose designs are excluded")
    m = sub.add_parser("measure", parents=[common])
    m.add_argument("--designs", required=True)
    m.add_argument("--out", required=True)
    m.add_argument("--calibration-bands", default=str(screening.PHASE20_CALIBRATION))
    m.add_argument("--buckling", type=int, default=12, help="designs per family with a single-solve buckling measurement (0 = none)")
    a = sub.add_parser("analyze", parents=[common])
    a.add_argument("--measure", required=True)
    a.add_argument("--out", required=True)
    a.add_argument("--calibration-bands", default=str(screening.PHASE20_CALIBRATION))
    args = parser.parse_args()
    {"design": design_sets, "measure": measure, "analyze": analyze}[args.cmd](args)


if __name__ == "__main__":
    main()
