#!/usr/bin/env python3
"""Freeze the Shell F2 screening calibration (Phase 21): datasets, bands, supported range.

    python3 tools/autodesign/freeze_calibration.py --calibration docs/evidence/phase20-f2-calibration.json --holdout docs/evidence/phase21-holdout.json \
        --out docs/evidence/phase21-f2-calibration.json

FIT SET  = the Phase 20 calibration designs (Latin hypercube seed 20 and the corners of the design box) + the generic held-out designs (independent Latin hypercube, the near-active
           and the thin/light strata). The bands are the one-sided split-conformal quantiles of calibration.py on the pooled errors (alpha = 0.1). Fitting on the pool after the
           held-out validation is the ordinary split-then-refit practice: the validation of the Phase 20 bands (docs/evidence/phase21-holdout-analysis.json) came first and is reported.
AUDIT SET = the optimiser-like designs. They are NEVER fitted. The frozen bands are checked against them (the shift audit) and the result is stored with the bands.
RANGE    = the bounding box (not the convex hull) of every feature (design parameters, F2 element size, size over thinnest wall, wall slendernesses) over the fit AND the audit designs.
           A design outside it is promoted, never rejected by F2 (SCREENING_OUT_OF_CALIBRATION_RANGE).
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import calibration
import holdout_f2 as H
import screening
from calibrate_f2 import QUANTITIES, rounded
from evaluator import DEFAULT_LIMITS


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()[:16]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--calibration", required=True)
    parser.add_argument("--holdout", required=True)
    parser.add_argument("--designs", default="docs/evidence/phase21-holdout-designs.json")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    cal = json.loads(Path(args.calibration).read_text())
    hold = json.loads(Path(args.holdout).read_text())
    old = screening.load_calibration(args.calibration)
    out = {"version": 2, "scope": "Shell F2 (family policy mesh) against the finest static shell level of the certification ladder, 2.5 mm; one-sided split-conformal bands, alpha = 0.1",
           "alpha": 0.1, "reference": cal["reference"],
           "datasets": {"calibration": {"file": args.calibration, "digest": digest(args.calibration), "seed": cal["seed"], "role": "fit"},
                        "heldout_designs": {"file": args.designs, "digest": digest(args.designs), "fingerprint": hold.get("fingerprint"), "roles": {"generic, near_active, thin_light": "fit", "optimiser": "audit (never fitted)"}},
                        "heldout_measure": {"file": args.holdout, "digest": digest(args.holdout)}},
           "families": {}}
    for key in ("ibeam", "channel"):
        fit_rows = [r for r in cal["families"][key]["rows"] if "F2" in r and "REF" in r]
        generic = [r for r in hold["families"][key]["rows"] if "F2" in r and r["group"] in ("generic", "near_active", "thin_light")]
        audit = [r for r in hold["families"][key]["rows"] if "F2" in r and r["group"] == "optimiser"]
        pooled = fit_rows + generic
        errors = {q: [(r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in pooled] for q in QUANTITIES}
        bands = calibration.bands(errors)
        domain = screening.domain_of(key, [r["design"] for r in pooled + audit])
        # the frozen bands against the audit set, and the Phase 20 bands against the same rows for comparison
        frozen = H.analyze_family(key, [dict(r, group=r["group"]) for r in audit], bands, DEFAULT_LIMITS, domain)
        previous = H.analyze_family(key, [dict(r, group=r["group"]) for r in audit], old[key]["bands"], DEFAULT_LIMITS, old[key]["domain"])
        out["families"][key] = {
            "n_fit": len(pooled), "n_calibration": len(fit_rows), "n_generic_heldout": len(generic), "n_audit": len(audit),
            "bands": bands, "domain": domain,
            "phase20_bands": {q: {k: b[k] for k in ("pessimism", "optimism", "n")} for q, b in old[key]["bands"].items()},
            "audit_with_frozen_bands": {q: {k: frozen["groups"]["optimiser"][q][k] for k in ("n", "pessimism_band", "misses_material", "misses_strict", "coverage", "coverage_strict", "max_excess_over_band",
                                                                                           "optimism_band", "optimism_misses", "optimism_misses_strict", "signed_min", "signed_max", "abs_mean", "abs_max")}
                                        for q in QUANTITIES} | {"_decisions": frozen["groups"]["optimiser"]["_decisions"]},
            "audit_with_phase20_bands": {q: {k: previous["groups"]["optimiser"][q][k] for k in ("misses_material", "misses_strict", "optimism_misses", "optimism_misses_strict")} for q in QUANTITIES}
            | {"_decisions": previous["groups"]["optimiser"]["_decisions"]},
            "out_of_range": {"behaviour": "SCREENING_OUT_OF_CALIBRATION_RANGE: no F2 rejection, never PROMOTE_LIKELY, promoted by mass order", "features": sorted(domain)},
        }
        print(key, "fit", len(pooled), "audit", len(audit), {q: (round(bands[q]["pessimism"] or 0, 4), round(bands[q]["optimism"] or 0, 4)) for q in QUANTITIES})
    Path(args.out).write_text(json.dumps(rounded(out), indent=1) + "\n")


if __name__ == "__main__":
    main()
