"""Diagnostic (NOT a gate, changes nothing): how many of the REAL series of an audit would be admitted to a bound by richardson.series_bound at other assumed noise levels eta.
    python3 eta_diagnostic.py <evidence.json from audit_report.py --evidence> <out.json>
The policy value (3e-4) is the one of the frozen pipeline; the other values only say what the data would need. Series are the stored values of the records, nominal coordinate 1/layers
and the measured local size of the line (as the pipeline does)."""
import json
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, "/data/lab/tools/autodesign")
import richardson as R  # noqa: E402

audit = Path(sys.argv[1])
ETAS = [3e-4, 1e-4, 3e-5, 1e-5, 1e-6, 0.0]
LAYERS = [2, 3, 4, 6]
result = {"etas": ETAS, "designs": {}}
total = {e: Counter() for e in ETAS}
lines_total = {e: Counter() for e in ETAS}
by_name = {e: Counter() for e in ETAS}
scatter = {}   # status -> list of (largest |increment| / |f|, last |increment| / |f|) at the policy eta
evidence = json.loads(Path(sys.argv[1]).read_text())
def _items(x):
    return x.items() if isinstance(x, dict) else enumerate(x)
for design in evidence["designs"]:
    per_design = {e: Counter() for e in ETAS}
    for zone, zinfo in _items(design["zones"]):
        for case, cinfo in _items(zinfo["cases"]):
            for scl in cinfo.get("scls", []):
                if not scl.get("admitted"):
                    continue
                size = scl.get("local_size_m")
                series = {"mb": scl.get("membrane_bending_vm_Pa"), "m": scl.get("membrane_vm_Pa")}
                if scl.get("nodal_conforming"):
                    series["nodal_mb"] = scl.get("nodal_membrane_bending_vm_Pa")
                    series["nodal_m"] = scl.get("nodal_membrane_vm_Pa")
                for eta in ETAS:
                    ok_all = True
                    for name, values in series.items():
                        if not values or len(values) != 4 or not size or len(size) != 4:
                            ok_all = False
                            continue
                        out = R.series_bound(values, [1.0 / n for n in LAYERS], size, eta=eta)
                        status = out.get("status")
                        if eta == ETAS[0]:
                            incs = [abs(values[i + 1] - values[i]) for i in range(3)]
                            scatter.setdefault(status, []).append((max(incs) / abs(values[-1]), incs[-1] / abs(values[-1])))
                        total[eta][status] += 1
                        by_name[eta][f"{name}:{status}"] += 1
                        per_design[eta][status] += 1
                        if status != "BOUNDED":
                            ok_all = False
                    lines_total[eta]["lines_all_series_bounded" if ok_all else "lines_not"] += 1
    result["designs"][design["id"]] = {str(e): dict(c) for e, c in per_design.items()}
result["series_total"] = {str(e): dict(c) for e, c in total.items()}
result["lines_total"] = {str(e): dict(c) for e, c in lines_total.items()}
def _q(v, q):
    v = sorted(v)
    return v[min(len(v) - 1, int(q * len(v)))]
result["scatter_at_policy_eta"] = {k: {"n": len(v), "largest_increment_over_value": {"median": _q([a for a, b in v], .5), "q90": _q([a for a, b in v], .9)}, "last_increment_over_value": {"median": _q([b for a, b in v], .5), "q90": _q([b for a, b in v], .9)}} for k, v in scatter.items()}
result["by_series_kind"] = {str(e): dict(sorted(c.items())) for e, c in by_name.items()}
Path(sys.argv[2]).write_text(json.dumps(result, indent=1))
for e in ETAS:
    n = sum(total[e].values())
    print(f"eta {e:g}: series {n}; " + ", ".join(f"{k} {v} ({100 * v / n:.1f} %)" for k, v in total[e].most_common()) + f"; lines fully bounded {lines_total[e]['lines_all_series_bounded']} of {sum(lines_total[e].values())}")

for e in (ETAS[0], 0.0):
    print("by kind, eta", e)
    for kind in ("mb", "m", "nodal_mb", "nodal_m"):
        row = {k.split(":")[1]: v for k, v in by_name[e].items() if k.startswith(kind + ":")}
        n = sum(row.values())
        print("  ", kind, n, {k: f"{100 * v / n:.0f} %" for k, v in sorted(row.items(), key=lambda x: -x[1])})

print("increments relative to the value, policy eta:")
for k, v in result["scatter_at_policy_eta"].items():
    print(f"  {k}: n {v['n']}, largest increment median {100 * v['largest_increment_over_value']['median']:.3f} % q90 {100 * v['largest_increment_over_value']['q90']:.3f} %, last increment median {100 * v['last_increment_over_value']['median']:.3f} % q90 {100 * v['last_increment_over_value']['q90']:.3f} %")
