"""Numerical evidence through the lab's own verification studies (Richardson / GCI).

A dedicated host on a private project copy applies the candidate geometry inside a draft,
creates a persistent ``verification.study`` record through Command Core and runs it. The
study refines the mesh with an exact ratio so the lab's extrapolation gate can open; if it
stays closed the caller sees that explicitly instead of a guessed error band.
"""
from contextlib import nullcontext
import math
import shutil
from pathlib import Path

from labclient import LabHost, LabError, failure_outcome
import problem as P

METRIC = {"displacement": 0, "von_mises": 1, "frequency": 2, "buckling": 6, "energy": 7, "reaction": 8,
          "section_displacement": 9, "stress_region": 10}


def run_study(exe, base_project, idmap, design, metric, workdir, tag, levels=3, initial=0.02, ratio=2.0,
              relative_tolerance=0.02, timeout=3000, compute="auto", gpu_slots=None, idealization=2, lateral=False, deadline=None,
              region=None, axis=None, statistic=0, percentile=95.0):
    """Return the lab's evidence record (dict) plus echo of the settings; never raises on solver failure."""
    workdir = Path(workdir)
    workdir.mkdir(parents=True, exist_ok=True)
    project = workdir / f"verify-{tag}.lab"
    if project.exists():
        shutil.rmtree(project)
        Path(str(project) + ".writer.lock").unlink(missing_ok=True)
    shutil.copytree(base_project, project)
    study_key = "modal_study" if metric == "frequency" else ("buckling_lateral_study" if lateral else "buckling_study") if metric == "buckling" else "lateral_study" if lateral else "static_study"
    if axis is None:
        axis = (1 if lateral else 2) if metric in ("section_displacement", "reaction") else 0
    lo, hi = region if region else ([0, 0, 0], [0, 0, 0])
    out = {"tag": tag, "metric": metric, "design": design, "initial": initial, "ratio": ratio, "levels_requested": levels}
    host = LabHost(exe, project, f"verify-{tag}", request_timeout=timeout, compute=compute, deadline=deadline)
    try:
        host.open_session(f"Numerical evidence ({metric}) for candidate {tag}")
        host.call("draft.create")
        for name, value in design.items():
            host.call("parameter.set", id=idmap["parameters"][name], expression=P.fmt_mm(value))
        if idmap["family"] == "channel":
            for key, value in idmap.items():
                if key.endswith("_idealization"):
                    host.call("structural.idealization.set", id=value, oy=float(design["bf"]) / 2000)
        study = idmap[study_key]
        # The wall-resultant load boxes follow this candidate's walls (same rule as the evaluator).
        for load_id, spec in zip(idmap.get(study_key[:-6] + "_loads", []), P.load_specs(idmap["family"], design, lateral)):
            host.call("structural.load.set", id=load_id, **spec)
        host.call("structural.bc.set", id=idmap[study_key[:-6] + "_clamp"], mask=7)
        # Ergaster owns bounded factor retries and reports the actual strategy.
        host.call("structural.study.set", id=study, preconditioner=4, element_order=2, idealization=idealization,
                  **({"modes": 3} if metric == "frequency" else {}))
        if idealization:
            host.call("structural.bc.set", id=idmap[study_key[:-6] + "_clamp"], mask=63)
        definition = host.call(
            "verification.study.set", version=1, target=study, source="0", domain=0, kind=0, levels=levels,
            metric=METRIC[metric], initial=initial, ratio=ratio, duration=1, absolute_tolerance=1e-9,
            relative_tolerance=relative_tolerance, name=f"{metric} mesh study {tag}",
            axis=axis, statistic=statistic, percentile=percentile, x0=lo[0], y0=lo[1], z0=lo[2], x1=hi[0], y1=hi[1], z1=hi[2])
        with (gpu_slots if gpu_slots is not None and compute != "cpu" else nullcontext()):
            result = host.call("verification.study.run", _timeout=timeout + 15.0, id=definition["result_id"],
                               timeout_s=max(1.0, timeout - 2.0))["data"]
        out["ok"] = True
        out["compute"] = result.get("compute", {})
        out["evidence"] = {k: v for k, v in result.items() if k not in ("compute", "backend_equivalence")}
        out["derived"] = derive(result)
    except LabError as err:
        out["ok"] = False
        out["outcome"] = failure_outcome(err.code)
        out["error"] = f"{err.code}: {err.message}"
    finally:
        host.close()
    return out


def celik_gci(values, resolutions):
    """Celik et al. (2008) GCI for three levels with non-constant refinement ratio.

    ``values``/``resolutions`` run coarse -> fine. Returns None when the sequence is not
    monotonic (oscillatory or stationary) so the caller can fall back explicitly.
    """
    if len(values) < 3:
        return None
    fc, fm, ff = values[-3:]
    hc, hm, hf = resolutions[-3:]
    e32, e21 = fc - fm, fm - ff                 # coarse-medium, medium-fine differences
    if e21 == 0 or e32 == 0 or e32 / e21 <= 0:
        return None
    r21, r32 = hm / hf, hc / hm
    s = 1.0 if e32 / e21 > 0 else -1.0
    p = abs(math.log(abs(e32 / e21))) / math.log(r21)
    for _ in range(200):
        q = math.log((r21 ** p - s) / (r32 ** p - s))
        new = abs(math.log(abs(e32 / e21)) + q) / math.log(r21)
        if abs(new - p) < 1e-10:
            p = new
            break
        p = new
    if not (0.05 < p < 8.0):
        return None
    extrapolated = (r21 ** p * ff - fm) / (r21 ** p - 1)
    approx_rel = abs((ff - fm) / ff)
    gci_rel = 1.25 * approx_rel / (r21 ** p - 1)
    return {"order": p, "extrapolated": extrapolated, "gci_rel": gci_rel, "gci_abs": gci_rel * abs(ff),
            "r21": r21, "r32": r32, "agent_computed": True}


def derive(result):
    """Finest value, GCI (agent-computed when the lab withholds extrapolation) and a conservative upper bound."""
    levels = result.get("levels", [])
    values = [lv["value"] for lv in levels]
    res = [lv["resolution"] for lv in levels]
    fine = values[-1] if values else None
    info = {"finest": fine, "confidence": result.get("confidence"), "trend": result.get("trend"),
            "criterion_met": result.get("criterion_met"),
            "lab_extrapolation_available": result.get("extrapolation_available"),
            "lab_warnings": result.get("warnings", []), "values": values, "resolutions": res}
    gci = celik_gci(values, res)
    if gci:
        info["gci"] = gci
        info["band_rel"] = gci["gci_rel"]
        info["band_source"] = ("Celik GCI computed by the agent (lab withheld extrapolation: irregular ratios)"
                               if not result.get("extrapolation_available") else "Celik GCI by the agent; lab extrapolation also available")
    elif len(values) >= 2 and fine:
        info["band_rel"] = 2 * abs(values[-1] - values[-2]) / abs(fine)
        info["band_source"] = "fallback: twice the last refinement change (non-monotonic or order out of range)"
    else:
        info["band_rel"] = None
        info["band_source"] = "unavailable"
    info["upper"] = fine * (1 + info["band_rel"]) if fine is not None and info["band_rel"] is not None else None
    return info
