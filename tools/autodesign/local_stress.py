"""Local linearized stress policy and local gate of the certification (Phase 23E). Standard library only.

WHAT IS GLOBAL_PASS. The local stress of the support zone and of the load-introduction zone is certified by LINEARIZATION THROUGH THE
WALL THICKNESS (stress classification lines, SCL; the decomposition of ASME VIII-2 Part 5, Annex 5-A: membrane + bending + peak; the ASME
allowable values are NOT used). The raw von Mises peak at the edge of a rigid sleeve or of a pad is a singularity of the idealization
(it grows with the mesh) and never enters a verdict; the linearized membrane and membrane + bending stresses converge.

LIMITS (conservative variant, S = the allowable of the design problem, ``problem.SIGMA_ALLOW``: the single source of truth)::

    equivalent (von Mises) stress of the membrane                  <= S
    equivalent (von Mises) stress of membrane + bending, 2 faces   <= S      (no factor 1.5 on bending, no primary / secondary split)

The peak (total - linearized) is computed and reported, state NOT_ASSESSED; fatigue is out of scope and the peak never enters a verdict.

POSITIONS (decided before any solve, from the geometry only, identical at every mesh level; Opus review recorded in the Phase 23E report):

* a wall of thickness t_A gets SCLs across its thickness on a grid: ``STATIONS`` equispaced positions along its clear width, the end
  stations at ``OFFSET_FACTOR * t_A`` from the plane of the inner face of the adjacent wall (or from the free edge) on the side of the wall,
  never inside the t x t corner square and never on the face of the adjacent wall (a line that ends at a re-entrant corner converges slowly);
* axial stations: support at ``pad + k t_A`` for k in SUPPORT_AXIAL_FACTORS (nothing inside the rigid sleeve), load at ``pad_start - t_A`` and
  in the middle of the pad;
* hotspots: for every refinement level the position of the maximum von Mises in the admitted window is projected on the wall (not closer
  than the first station to the discontinuity) and the union of these positions adds SCLs that are evaluated on EVERY level;
* SCLs closer than ``d_cut`` to the artificial boundary of the submodel are not admitted; the span is chosen so that none of the grid
  stations is (rounded up to 10 mm); a posteriori, if any admitted SCL has a piece in a tetrahedron that owns a node of the cut at any level, the
  span is doubled ONCE and the zone is re-run; if it persists the zone is UNVERIFIED (SCL_IN_CUT_ZONE).

VERDICT. Per SCL the series over the refinement levels (membrane + bending, membrane; each in the variant of the stress integration and, on a conforming
mesh plane, of the nodal forces) go through the lab's convergence classification and through ``series_gate``: the discretization band comes from ``richardson.series_bound``
(Celik et al. 2008 for non-uniform ladders; the observed order ADMITS a series, the band is computed at the order floor; no rule reads raw increments), PASS needs a bound
whose conservative end is <= S and a classification that is CONVERGED or HOTSPOT_SENSITIVE, FAIL needs a bound whose optimistic end exceeds S, everything else is
UNVERIFIED. There is no margin rule (removed in Phase 23G: it had no sound base for non-asymptotic series). A zone is FAIL if any admitted SCL is FAIL, PASS if its transfer
gate passes, no SCL fell in the cut, the mesh meets the quality thresholds and every admitted SCL is PASS; otherwise UNVERIFIED. Every SCL is reported with its series, status,
conservative bound, peak (NOT_ASSESSED) and, if discarded, why. The rules are stated once, in docs/AUTODESIGN_CERTIFICATION_POLICY.md (Part I).
"""
import hashlib
import json
import math

import problem as P
import richardson as R

POLICY = {
    "name": "phase23g-local-scl-v3",
    "allowable_Pa": "problem.SIGMA_ALLOW",
    "linearization": {"membrane": "mean of the six components", "bending": "in-plane components t1t1,t2t2,t1t2 only (nn,t2n,nt1 membrane-only)",
                      "integration": "exact piecewise (affine element stress), one owner element per sub-interval",
                      "equivalent": "von Mises; membrane+bending is the larger of the two faces", "peak": "total minus linearized, NOT_ASSESSED"},
    "scl": {"stations": 9, "offset_factor": 1.0, "support_axial_factors": [1.0, 3.0], "load_axial": ["pad_start_minus_t", "mid_pad"], "shrink": 1e-6,
            "corner_square_excluded": True, "hotspot_projection": "not closer than the first station to the discontinuity"},
    "cut": {"d_cut": "max(3 t_max, coarsest requested local size)", "span_rounding_m": 0.01, "double_span_once": True},
    "mesh": {"thin_wall": {"layers": [2, 3, 4, 6], "growth": 1.2, "min_factor": 1.5, "max_factor": 4.0, "flat_axial": "(distance from the plane to the far end of the admitted window + 2 t_max) / t_max",
                           "flat_plane": 2.0, "line_planes": "k t_i, k = 1, 3, every wall thickness t_i on the free side of every plane", "cells": "uniform along the walls, near zone cells in [min_factor/2, min_factor] delta"},
             "iterations": 100000, "solve_timeout_s": 14400, "session_timeout_s": 43200, "cut_exclusion_floor_m": 0.012, "parent_shell_size_m": 0.0025, "pad_m": 0.01, "span_m": 0.03, "relative_tolerance": 0.03},
    "quality": {"near_radius_thicknesses": 2.0, "near_min_scaled_jacobian": 0.2, "far_min_scaled_jacobian": 0.02, "gate": "a mesh below a threshold makes the zone UNVERIFIED (MESH_QUALITY_BELOW_THRESHOLD)"},
    "nodal": {"half_width_thicknesses": 0.5, "variant": "traction components t1t1, t1t2, nt1 of the section from the nodal forces of the elements on the free side; the others from the stress integration",
              "lines": "grid lines on a conforming mesh plane at every level; hotspot lines and the lines on a loaded surface use the stress integration only", "verdict": "all series of the line, integration and nodal, must pass"},
    "transfer_bound": 0.05,
    "bounds": {"module": "richardson", "p_min": R.P_MIN, "p_formal": R.P_FORMAL, "p_max": R.P_MAX, "order_delta": R.ORDER_DELTA, "fs": R.FS, "eta": R.ETA, "levels": R.LEVELS_USED,
               "band_limit": R.BAND_LIMIT, "band_order": "p_min (the observed order admits, it does not size the band)", "coordinates": "nominal t/layers and measured local size, larger band",
               "max_local_size_over_wall": 2.0, "margin_rule": "removed"},
    "zones": ["support_zone", "load_introduction"],
    "idealizations": ["rigid clamp: the sleeve is an infinitely stiff support and overestimates the edge moment", "zero-radius (sharp) section corners",
                      "linear buckling of the perfect geometry, no imperfection, no knock-down", "no plastic-collapse check", "fatigue not assessed",
                      "the local T10 mesh has 2 to 6 layers across every wall (graded thin-wall sweep, mesher version 4): the linearization is exact for the affine element field, the peak (non-linear part of the through-thickness stress) is reported and never decides",
                      "local verification of the nominal design only; the robust stage is global"],
}


def policy_hash():
    """Short digest of the frozen constants: it is written in every certificate that used the local gate."""
    return hashlib.sha256(json.dumps(POLICY, sort_keys=True).encode()).hexdigest()[:16]


def allowable():
    return P.SIGMA_ALLOW


PAD_M = POLICY["mesh"]["pad_m"]
STATIONS = POLICY["scl"]["stations"]
OFFSET_FACTOR = POLICY["scl"]["offset_factor"]
SUPPORT_AXIAL_FACTORS = tuple(POLICY["scl"]["support_axial_factors"])
SHRINK = POLICY["scl"]["shrink"]
THIN_WALL = POLICY["mesh"]["thin_wall"]
ITERATIONS = POLICY["mesh"]["iterations"]
SOLVE_TIMEOUT_S = POLICY["mesh"]["solve_timeout_s"]
SESSION_TIMEOUT_S = POLICY["mesh"]["session_timeout_s"]
QUALITY = POLICY["quality"]
NODAL_HALF_WIDTH = POLICY["nodal"]["half_width_thicknesses"]
LAYERS = tuple(THIN_WALL["layers"])
CUT_FLOOR_M = POLICY["mesh"]["cut_exclusion_floor_m"]
SPAN_ROUND_M = POLICY["cut"]["span_rounding_m"]
MAX_LOCAL_SIZE_OVER_WALL = POLICY["bounds"]["max_local_size_over_wall"]
TRANSFER_BOUND = POLICY["transfer_bound"]
ZONES = ("support_zone", "load_introduction")


# ---------------------------------------------------------------------------------------------------------------- geometry
def _dims(family, design):
    """(width W or bf, depth H, web tw, flange tf) in metres, as the CAD holds them after the six-digit expression rounding."""
    m = P.expression_value_m
    width = design.get("W", design.get("bf"))
    return m(width), m(design["H"]), m(design["tw"]), m(design["tf"])


def walls(family, design):
    """The wall segments of the section, in metres: dicts with the name, thickness, the axis across the thickness ('y' or 'z'), the coordinate of
    the mid-plane on it, the axis along the wall, its clear range [lo, hi] (between the inner faces of the adjacent walls or up to the free
    edge) and the station coordinates (STATIONS equispaced between lo + e and hi - e, e = OFFSET_FACTOR * thickness)."""
    w, h, tw, tf = _dims(family, design)
    out = []

    def segment(name, thickness, across, centre, along, lo, hi):
        e = OFFSET_FACTOR * thickness
        a, b = lo + e, hi - e
        stations = [a + (b - a) * k / (STATIONS - 1) for k in range(STATIONS)] if b > a else []
        out.append({"name": name, "thickness": thickness, "across": across, "centre": centre, "along": along, "range": (lo, hi), "stations": stations})

    clear = h / 2 - tf                                       # half of the clear web height
    if family == "box":
        for sign, label in ((1, "web_+y"), (-1, "web_-y")):
            segment(label, tw, "y", sign * (w - tw) / 2, "z", -clear, clear)
        for sign, label in ((1, "flange_+z"), (-1, "flange_-z")):
            segment(label, tf, "z", sign * (h - tf) / 2, "y", -(w / 2 - tw), w / 2 - tw)
    elif family == "ibeam":
        segment("web", tw, "y", 0.0, "z", -clear, clear)
        for sign, label in ((1, "+z"), (-1, "-z")):
            segment("flange_" + label + "_+y", tf, "z", sign * (h - tf) / 2, "y", tw / 2, w / 2)
            segment("flange_" + label + "_-y", tf, "z", sign * (h - tf) / 2, "y", -w / 2, -tw / 2)
        for item in out:                                     # the -y halves run from the free tip to the web face: keep increasing coordinates
            item["stations"] = sorted(item["stations"])
    elif family == "channel":
        segment("web", tw, "y", tw / 2, "z", -clear, clear)
        for sign, label in ((1, "flange_+z"), (-1, "flange_-z")):
            segment(label, tf, "z", sign * (h - tf) / 2, "y", tw, w)
    else:
        raise KeyError(f"no wall model for the section family {family!r}")
    return out


def axial_stations(zone, thickness, length=None):
    """x positions (m) of the axial stations of a wall of the given thickness in a zone."""
    length = P.BOOM_LENGTH_M if length is None else length
    if zone == "support_zone":
        return [PAD_M + k * thickness for k in SUPPORT_AXIAL_FACTORS]
    if zone == "load_introduction":
        start = length - PAD_M
        return [start - thickness, 0.5 * (start + length)]
    raise ValueError(f"unknown zone {zone!r}")


def d_cut(design, family, coarsest=None):
    """Distance from the artificial boundary of a submodel within which an SCL is not admitted."""
    _, _, tw, tf = _dims(family, design)
    return max(3 * max(tw, tf), (CUT_FLOOR_M if coarsest is None else coarsest))


def span_for(design, family, zone):
    """Retained span (m) of the submodel: every grid station is at least d_cut from the cut, rounded up to 10 mm (never below the default span)."""
    cut = d_cut(design, family)
    thickest = max(w["thickness"] for w in walls(family, design))
    if zone == "support_zone":
        reach = PAD_M + max(SUPPORT_AXIAL_FACTORS) * thickest + cut             # distance of the cut from the clamp face
    else:
        reach = PAD_M + thickest + cut                                           # the cut is this far before the tip, the first station is pad + t from the tip
    return max(POLICY["mesh"]["span_m"], math.ceil(reach / SPAN_ROUND_M - 1e-9) * SPAN_ROUND_M)


def admitted_x(zone, span, cut, length=None):
    """The interval of x (m) in which an SCL is admitted for the verdict."""
    length = P.BOOM_LENGTH_M if length is None else length
    if zone == "support_zone":
        return (PAD_M, span - cut)
    return (length - span + cut, length)


def scl_line(wall, x, along):
    """(start, end) points in metres of the SCL across ``wall`` at axial position x and coordinate ``along`` on the wall, shrunk at both ends by SHRINK * t."""
    t, c = wall["thickness"], wall["centre"]
    lo, hi = c - 0.5 * t * (1 - SHRINK), c + 0.5 * t * (1 - SHRINK)
    if wall["across"] == "z":
        return [x, along, lo], [x, along, hi]            # across z at (y = along)
    return [x, lo, along], [x, hi, along]                # across y at (z = along)


def grid(family, design, zone):
    """The SCLs of the grid for a zone: list of dicts (id, wall, x, along, start, end, kind='grid', axial direction away from the discontinuity)."""
    away = [1.0, 0.0, 0.0] if zone == "support_zone" else [-1.0, 0.0, 0.0]
    lines = []
    for wall in walls(family, design):
        for ix, x in enumerate(axial_stations(zone, wall["thickness"])):
            for ia, along in enumerate(wall["stations"]):
                start, end = scl_line(wall, x, along)
                lines.append({"id": f"{wall['name']}/x{ix}/s{ia}", "wall": wall["name"], "kind": "grid", "x": x, "along": along,
                              "start": start, "end": end, "axial": away, "thickness": wall["thickness"]})
    return lines


def project_hotspot(family, design, zone, point, window):
    """The SCL (or two, in a corner) that carries a raw-peak position: the wall segment nearest to the point, the position clamped to the stations of
    the grid (no closer to the discontinuity than the first axial station, inside the admitted window and between the end stations of the wall)."""
    x, y, z = point
    away = [1.0, 0.0, 0.0] if zone == "support_zone" else [-1.0, 0.0, 0.0]
    best = None
    for wall in walls(family, design):
        if not wall["stations"]:
            continue
        across, along = (y, z) if wall["across"] == "y" else (z, y)
        lo, hi = wall["range"]
        distance = abs(across - wall["centre"]) - 0.5 * wall["thickness"]
        distance = max(distance, 0.0) + max(lo - along, 0.0, along - hi)
        if best is None or distance < best[0]:
            best = (distance, wall, along)
    _, wall, along = best
    t = wall["thickness"]
    if zone == "support_zone":
        x = min(max(x, PAD_M + OFFSET_FACTOR * t), window[1])                 # not within one thickness of the sleeve edge, not past the admitted window
    else:
        start = P.BOOM_LENGTH_M - PAD_M
        x = min(max(x, window[0]), P.BOOM_LENGTH_M - t)                       # not on the free end face
        if abs(x - start) < OFFSET_FACTOR * t:                                # not within one thickness of the pad edge: put it on the first station before the pad
            x = start - OFFSET_FACTOR * t
    along = min(max(along, wall["stations"][0]), wall["stations"][-1])
    start, end = scl_line(wall, x, along)
    return {"wall": wall["name"], "kind": "hotspot", "x": x, "along": along, "start": start, "end": end, "axial": away, "thickness": wall["thickness"],
            "id": f"hotspot/{wall['name']}/x{x * 1e3:.3f}/s{along * 1e3:.3f}"}


def unique_lines(lines):
    """Lines at identical positions (to a micrometre) are one SCL; the grid wins over the hotspot."""
    seen, out = set(), []
    for line in sorted(lines, key=lambda item: item["kind"] != "grid"):
        key = (line["wall"], round(line["x"] * 1e6), round(line["along"] * 1e6))
        if key not in seen:
            seen.add(key)
            out.append(line)
    return out


# ----------------------------------------------------------------------------------------------------------------- verdicts
VARIANTS = (("membrane_bending", "integration"), ("membrane", "integration"), ("nodal_membrane_bending", "nodal"), ("nodal_membrane", "nodal"))


def series_of(values, nominal, measured, converged, thickness, classification=None):
    """One series of a line for ``series_gate``: the values per level (coarse -> fine), the nominal size t / layers and the measured local size of the line per level
    (None where unknown), whether every solve converged to its tolerance, the wall thickness and the classification status of the lab (None where the lab has none)."""
    return {"values": list(values), "nominal": list(nominal), "measured": list(measured), "converged": bool(converged), "thickness": thickness, "classification": classification}


def series_gate(series, limit):
    """One series of one SCL against the limit. The band comes from ``richardson.series_bound`` on the nominal and the measured size; no rule reads raw increments.
    PASS: a bound whose conservative end (fine + band) is <= limit and, where the lab classified the series, a classification that is CONVERGED or HOTSPOT_SENSITIVE
    (the lab's rule 'finest local size above twice the wall' also applies to series it did not classify). FAIL: a bound whose optimistic end (fine - band) exceeds the
    limit, unless the lab classified the series UNVERIFIED (its numbers may be an artifact). Anything else is UNVERIFIED, with the reason."""
    import certification as C
    import richardson as R
    values = series["values"]
    fine = values[-1] if values else None
    out = {"status": C.UNVERIFIED, "stress_status": series.get("classification"), "limit": limit, "fine": fine, "reason": None, "band": None, "conservative": None,
           "optimistic": None, "richardson": None}
    if len(values) < R.LEVELS_USED or not series.get("converged") or not all(math.isfinite(v) for v in values):
        out["reason"] = "SERIES_NOT_USABLE"
        return out
    measured, thickness = series["measured"], series.get("thickness")
    if any(m is None for m in measured) or not thickness:
        out["reason"] = "LOCAL_SIZE_MISSING"
        return out
    if measured[-1] > MAX_LOCAL_SIZE_OVER_WALL * thickness:
        out["reason"] = "RESOLUTION_ABOVE_TWICE_THE_WALL"
        return out
    found = R.series_bound(values, series["nominal"], measured)
    out["richardson"] = {k: found.get(k) for k in ("status", "band", "band_literal", "orders", "governing", "band_computed")}
    if found["status"] != "BOUNDED":
        out["reason"] = found["status"]
        return out
    band = found["band"]
    out.update(band=band, conservative=fine + band, optimistic=fine - band)
    classification = series.get("classification")
    if out["optimistic"] > limit and classification != "UNVERIFIED":
        out["status"] = C.FAIL
    elif out["conservative"] <= limit:
        if classification is None or classification == "CONVERGED":
            out["status"] = C.PASS
        elif classification == "HOTSPOT_SENSITIVE":
            out["status"], out["evidence_strength"] = C.PASS, "HOTSPOT_BOUNDED"
        else:
            out["reason"] = f"governing stress metric is {classification}"
    else:
        out["reason"] = "BOUND_ABOVE_LIMIT"
    return out


def scl_verdict(gates):
    """The SCL status from its series (``gates``: name -> ``series_gate`` result; the nodal ones only on a conforming plane): FAIL if any fails, PASS if all pass, UNVERIFIED
    otherwise. The conservative value is the largest over the series (the most unfavourable variant), ``value_Pa`` the largest finest-level value (a number, not a bound: it
    ranks lines that have no bound)."""
    import certification as C
    statuses = [g["status"] for g in gates.values()]
    status = C.FAIL if C.FAIL in statuses else C.PASS if statuses and all(x == C.PASS for x in statuses) else C.UNVERIFIED
    bound = [g["conservative"] for g in gates.values() if g.get("conservative") is not None]
    out = {"status": status, "conservative_Pa": max(bound) if bound and len(bound) == len(gates) else None,
           "value_Pa": max((g["fine"] for g in gates.values() if g.get("fine") is not None), default=None)}
    out.update(gates)
    return out


def _rank(verdict):
    return verdict.get("conservative_Pa") or verdict.get("value_Pa") or 0.0


def zone_verdict(scls, transfer_status, limit, *, cut_problem=False, quality_problem=False):
    """Aggregate the admitted SCLs of a zone. ``scls``: SCL records (``verdict``, ``admitted``). FAIL if any admitted SCL fails; PASS only if the transfer gate passes,
    no SCL fell in the cut, the mesh meets the quality thresholds and every admitted SCL is PASS; otherwise UNVERIFIED. The governing SCL is the one with the largest
    conservative bound, or the largest finest-level value where it has no bound (``bounded`` says which)."""
    import certification as C
    admitted = [s for s in scls if s.get("admitted")]
    out = {"limit_Pa": limit, "scl_count": len(scls), "admitted": len(admitted), "discarded": [s["id"] for s in scls if not s.get("admitted")]}
    ranked = sorted(admitted, key=lambda s: -_rank(s["verdict"]))
    if ranked:
        top = ranked[0]
        out["governing"] = {"id": top["id"], "wall": top["wall"], "kind": top["kind"], "bound_Pa": _rank(top["verdict"]), "conservative_Pa": top["verdict"].get("conservative_Pa"),
                            "bounded": top["verdict"].get("conservative_Pa") is not None, "margin": limit / _rank(top["verdict"]) if _rank(top["verdict"]) else None,
                            "status": top["verdict"]["status"]}
    counts = {}
    for s in admitted:
        counts[s["verdict"]["status"]] = counts.get(s["verdict"]["status"], 0) + 1
    out["status_counts"] = counts
    reasons = {}
    for s in admitted:
        if s["verdict"]["status"] != C.PASS:
            for name, g in s["verdict"].items():
                if isinstance(g, dict) and g.get("status") != C.PASS and g.get("reason"):
                    reasons[g["reason"]] = reasons.get(g["reason"], 0) + 1
    out["open_reasons"] = reasons
    statuses = [s["verdict"]["status"] for s in admitted]
    if C.FAIL in statuses:
        out.update(status=C.FAIL, reason="PHYSICAL_VIOLATION")
    elif transfer_status != C.PASS:
        out.update(status=C.UNVERIFIED, reason=f"TRANSFER_{transfer_status}")
    elif cut_problem:
        out.update(status=C.UNVERIFIED, reason="SCL_IN_CUT_ZONE")
    elif quality_problem:
        out.update(status=C.UNVERIFIED, reason="MESH_QUALITY_BELOW_THRESHOLD")
    elif not admitted:
        out.update(status=C.UNVERIFIED, reason="NO_ADMITTED_SCL")
    elif any(x != C.PASS for x in statuses):
        out.update(status=C.UNVERIFIED, reason="SCL_UNVERIFIED")
    else:
        out.update(status=C.PASS, reason="ALL_ADMITTED_SCL_PASS")
    return out


# ------------------------------------------------------------------------------------------------------------------ the run
def _batches(lines, size=24):          # the audit record of a call keeps 4095 bytes of arguments: 24 lines of nine rounded numbers fit
    for i in range(0, len(lines), size):
        yield lines[i:i + size]


def _flat(line):
    return [round(v, 10) for v in list(line["start"]) + list(line["end"]) + list(line["axial"])]


def evaluate_lines(host, result_ids, lines, tolerance):
    """The SCL series of ``lines`` on the refined local results (24 lines per call): [(line, API item)] and the transfer evidence of the finest level."""
    out, transfer = [], None
    for batch in _batches(lines):
        reply = host.data("structural.submodel.scl.series", ids=result_ids, lines=[v for line in batch for v in _flat(line)], tolerance=tolerance)
        transfer = reply["transfer"]
        out.extend(zip(batch, reply["lines"]))
    return out, transfer


def transfer_gate(transfer):
    """The existing transfer gate on the finest level: the submodel is balanced (not stale; interface force and moment against the global section within
    TRANSFER_BOUND, 5 %) and at least one interface is measured. The submodel diagnostic status (junction projection, cut location, refinement not
    proved) is reported but is not part of this gate: the cut is covered by the d_cut exclusion, the refinement by the SCL series themselves."""
    import certification as C
    interfaces = [i for i in transfer.get("interfaces", []) if i.get("measured")]
    worst = max((max(i["force_discrepancy"], i["moment_discrepancy"]) for i in interfaces), default=None)
    details = {"status": transfer.get("status"), "diagnostic_status": transfer.get("diagnostic_status"), "worst_discrepancy": worst, "bound": TRANSFER_BOUND,
               "measured_interfaces": len(interfaces)}
    ok = bool(interfaces) and worst is not None and worst <= TRANSFER_BOUND and transfer.get("status") == "LOCAL_UNVERIFIED"
    return (C.PASS if ok else C.UNVERIFIED), details


def evidence_view(item):
    """One series of the API as the verdict reads it (levels, lab classification); the trend and the GCI of the lab are not used (they read raw increments)."""
    if not item or "error" in item:
        return None
    return {"levels": item["levels"], "stress_evidence": item["stress_evidence"], "confidence": item["confidence"], "evidence_verified": item["evidence_verified"]}


NODAL_KEYS = {"nodal_membrane_bending": "membrane_bending_vm", "nodal_membrane": "membrane_vm"}


def scl_record(line, item, window, limit):
    """One SCL with its per-level quantities, its verdict, whether it is admitted and, if not, why. The verdict has up to four series: membrane + bending and membrane
    by stress integration, and (only if the line lies on a conforming mesh plane at every level) the same two with the traction components from the nodal forces."""
    import certification as C
    record = {key: line[key] for key in ("id", "wall", "kind", "x", "along", "thickness")}
    levels = item.get("levels", [])
    record["levels"] = levels
    record["peak"] = {"status": "NOT_ASSESSED", "tensor_vm_Pa": [l.get("peak_tensor") for l in levels], "difference_vm_Pa": [l.get("peak_difference") for l in levels],
                      "note": "PEAK_NOT_RESOLVED: the layers across the wall resolve the linear stress, not a notch peak; never part of a verdict"}
    record["cut_pieces"] = [l.get("cut_pieces") for l in levels]
    record["local_size_m"] = [l.get("local_size") for l in levels]
    record["local_size_over_thickness"] = [(l["local_size"] / l["thickness"]) if l.get("local_size") and l.get("thickness") else None for l in levels]
    record["admitted"], record["discard_reason"] = True, None
    if not (window[0] - 1e-9 <= line["x"] <= window[1] + 1e-9):
        record["admitted"], record["discard_reason"] = False, "WITHIN_CUT_EXCLUSION_OR_SLEEVE"
    mb, m = evidence_view(item.get("membrane_bending")), evidence_view(item.get("membrane"))
    if any("error" in l for l in levels) or mb is None or m is None:
        record["verdict"] = {"status": C.UNVERIFIED, "reason": "SCL_NOT_EVALUATED", "conservative_Pa": None, "value_Pa": None}
        record["nodal_plane"] = None
        return record
    sizes = [l.get("local_size") for l in levels]
    gates = {}
    for name, view in (("membrane_bending", mb), ("membrane", m)):
        values = [lv["value"] for lv in view["levels"]]
        gates[name] = series_gate(series_of(values, [lv["resolution"] for lv in view["levels"]], sizes, all(lv.get("converged") for lv in view["levels"]), line["thickness"],
                                            view["stress_evidence"].get("status")), limit)
    nodal = [l.get("nodal") for l in levels]
    conforming = bool(nodal) and all(n and n.get("conforming") for n in nodal)
    record["nodal_plane"] = {"conforming": conforming, "levels": nodal}
    if conforming:
        for name, key in NODAL_KEYS.items():
            values = [n[key] for n in nodal]
            gates[name] = series_gate(series_of(values, [lv["resolution"] for lv in mb["levels"]], sizes, True, line["thickness"], None), limit)
    record["verdict"] = scl_verdict(gates)
    record["membrane_bending_vm_Pa"] = [l["membrane_bending_vm"] for l in levels]
    record["membrane_vm_Pa"] = [l["membrane_vm"] for l in levels]
    if conforming:
        record["nodal_membrane_bending_vm_Pa"] = [n["membrane_bending_vm"] for n in nodal]
        record["nodal_membrane_vm_Pa"] = [n["membrane_vm"] for n in nodal]
    return record


def cut_problem(records):
    """True when an admitted SCL has a piece in a tetrahedron that owns a node of the artificial boundary at some level."""
    return any(r["admitted"] and any((c or 0) > 0 for c in r["cut_pieces"]) for r in records)


def hotspot_window(zone, span, cut, length=None):
    length = P.BOOM_LENGTH_M if length is None else length
    lo, hi = admitted_x(zone, span, cut, length)
    return lo, hi


# -------------------------------------------------------------------------------------------- section equilibrium (A5, evidence only)
def near_zone_extent(family, design, zone, window, length=None):
    """`thin_flat_axial` of the zone, in thicknesses of the thickest wall: the free side of the plane of the sleeve (or of the pad) is meshed with the isotropic cells of the quality
    rule as far as the far end of the admitted window (where a hotspot line may be put) plus the radius 2 t of its neighbourhood."""
    length = P.BOOM_LENGTH_M if length is None else length
    t = max(w["thickness"] for w in walls(family, design))
    reach = (window[1] - PAD_M) if zone == "support_zone" else ((length - PAD_M) - window[0])
    return (reach + QUALITY["near_radius_thicknesses"] * t) / t


def section_planes(family, design, zone, window, length=None):
    """x positions (m) of the complete cross-sections whose stress resultant is compared with the known loads: the plane of the sleeve edge or of the pad
    edge (the closest to the discontinuity) and the planes 1, 2 and 3 thicknesses away from it on the free side, inside the admitted window."""
    length = P.BOOM_LENGTH_M if length is None else length
    t = max(w["thickness"] for w in walls(family, design))
    if zone == "support_zone":
        planes = [PAD_M + k * t for k in (0.0, 1.0, 2.0, 3.0)]
    else:
        planes = [length - PAD_M - k * t for k in (0.0, 1.0, 2.0, 3.0)]
    return [round(x, 9) for x in sorted(planes) if window[0] - 1e-9 <= x <= window[1] + 1e-9]


def expected_resultant(family, design, case, x, length=None):
    """Force and moment about (x, 0, 0) of the loads on the part of the boom beyond the plane x (before the pad edge: the whole tip load), from the load
    specification of the problem: the forces are N, the application points the centres of the loaded wall sections at the tip."""
    length = P.BOOM_LENGTH_M if length is None else length
    force, moment = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]
    for spec in P.load_specs(family, design, case == "lateral"):
        f = [spec.get("x", 0.0), spec.get("y", 0.0), spec.get("z", 0.0)]
        r = [length - x, spec["py"], spec["pz"]]
        for k in range(3):
            force[k] += f[k]
        moment[0] += r[1] * f[2] - r[2] * f[1]
        moment[1] += r[2] * f[0] - r[0] * f[2]
        moment[2] += r[0] * f[1] - r[1] * f[0]
    return force, moment


def section_equilibrium(host, result_id, family, design, case, x):
    """The traction resultant of the complete section x of one local result against the equilibrium of the known loads, in two variants: the stress integral over the plane
    (``structural.stress.section``) and, where x is a mesh plane, the nodal forces of the elements on its + side (``structural.stress.plane``). Three figures per variant: the
    transverse force (the shear) against the transverse load, the axial force relative to the force of the bending couple |M| / depth (it is the difference of two large tensions and
    compressions, not a load), and the moment (norm of the difference over the norm of the expected). The deviation holds the error of the transfer of the displacements from
    the parent shell as well as the discretization; ``section_convergence`` separates the mesh. For the nodal variant the deviation splits in three, exactly: the known load
    against the force beyond the plane (``transfer_error``: what the cut transmits, the error of the displacement transfer), that against the nodal traction (``solver_residual``: the
    equilibrium residual of the solve, which the identity ``identity_force`` of the nodal sums with the reactions leaves out) and the stress-integral deficit
    (``integration_deficit``: the integral of the stress over the plane against the nodal traction, the part that refinement of the integral does not close at the edge of a rigid
    sleeve). Evidence, never a gate."""
    found = host.data("structural.stress.section", id=result_id, axis=0, position=x, origin=[x, 0.0, 0.0])
    force, moment = expected_resultant(family, design, case, x)
    norm = lambda v: math.sqrt(sum(c * c for c in v))
    diff = lambda a, b: [p - q for p, q in zip(a, b)]
    f, m = found["force_N"], found["moment_Nm"]
    out = {"x_m": x, "force_N": f, "moment_Nm": m, "expected_force_N": force, "expected_moment_Nm": moment,
           "shear_error": norm(diff(f[1:], force[1:])) / max(norm(force[1:]), 1e-30), "axial_error": abs(f[0]) / max(norm(moment) / P.section_extent_m(design), 1e-30),
           "moment_error": norm(diff(m, moment)) / max(norm(moment), 1e-30), "force_error": norm(diff(f, force)) / max(norm(force), 1e-30), "area_m2": found["area_m2"]}
    plane = host.data("structural.stress.plane", id=result_id, axis=0, position=x, origin=[x, 0.0, 0.0])
    nodal = {"conforming": plane["conforming"], "plane_m": plane["plane_m"]}
    if plane["conforming"]:
        fn, mn, fb = plane["traction_force_N"], plane["traction_moment_Nm"], plane["beyond_force_N"]
        nodal.update(force_N=fn, moment_Nm=mn, beyond_force_N=fb, beyond_moment_Nm=plane["beyond_moment_Nm"], applied_beyond_N=plane["applied_beyond_N"],
                     reaction_beyond_N=plane["reaction_beyond_N"], identity_force=plane["identity_force"], identity_moment=plane["identity_moment"],
                     shear_error=norm(diff(fn[1:], force[1:])) / max(norm(force[1:]), 1e-30), axial_error=abs(fn[0]) / max(norm(moment) / P.section_extent_m(design), 1e-30),
                     moment_error=norm(diff(mn, moment)) / max(norm(moment), 1e-30),
                     transfer_error=norm(diff(fb[1:], force[1:])) / max(norm(force[1:]), 1e-30), solver_residual=norm(diff(fn[1:], fb[1:])) / max(norm(force[1:]), 1e-30),
                     integration_deficit=norm(diff(f[1:], fn[1:])) / max(norm(force[1:]), 1e-30))
    out["nodal"] = nodal
    return out


def section_convergence(levels):
    """The part of the section equilibrium that belongs to the MESH: the change of the stress resultant of every section between successive levels, relative to the
    expected resultant (the deviation from the known loads, ``section_equilibrium``, also holds the error of the displacement transfer from the parent shell, which no
    refinement of the local mesh removes: the transfer gate bounds it against the larger of the force and the moment over the section radius)."""
    norm = lambda v: math.sqrt(sum(c * c for c in v))
    out = []
    for j in range(len(levels[0]["section_equilibrium"])):
        first = levels[0]["section_equilibrium"][j]
        fn, mn = max(norm(first["expected_force_N"]), 1e-30), max(norm(first["expected_moment_Nm"]), 1e-30)
        row = {"x_m": first["x_m"], "force_change": [], "moment_change": []}
        for a, b in zip(levels, levels[1:]):
            sa, sb = a["section_equilibrium"][j], b["section_equilibrium"][j]
            row["force_change"].append(norm([p - q for p, q in zip(sb["force_N"], sa["force_N"])]) / fn)
            row["moment_change"].append(norm([p - q for p, q in zip(sb["moment_Nm"], sa["moment_Nm"])]) / mn)
        out.append(row)
    return out


def mesh_quality(host, result_ids, lines, thickest):
    """The scaled Jacobian of the tetrahedra of every level against ALL the lines of the zone (the grid and the hotspot lines): the tetrahedra within 2 t of a line need
    QUALITY['near_min_scaled_jacobian'], every tetrahedron QUALITY['far_min_scaled_jacobian'] (``structural.mesh.quality``). The call keeps 4095 bytes of arguments, so the
    lines go in batches; the minimum over the batches is the minimum near the union, the count below the near threshold is the sum (any batch with one is a violation), the number of
    tetrahedra near a line the largest of the batches (a lower bound of the union)."""
    flat = [[round(v, 9) for v in list(line["start"]) + list(line["end"])] for line in lines]
    out = []
    for rid in result_ids:
        merged = None
        for batch in _batches(flat, 24):
            item = host.data("structural.mesh.quality", id=rid, lines=[v for line in batch for v in line], radius=QUALITY["near_radius_thicknesses"] * thickest,
                             near_threshold=QUALITY["near_min_scaled_jacobian"], far_threshold=QUALITY["far_min_scaled_jacobian"])
            if merged is None:
                merged = dict(item, lines=len(flat), batches=1)
            else:
                merged["near_scaled_jacobian_min"] = min(merged["near_scaled_jacobian_min"], item["near_scaled_jacobian_min"])
                merged["below_near_threshold_near"] += item["below_near_threshold_near"]
                merged["near_elements"] = max(merged["near_elements"], item["near_elements"])
                merged["batches"] += 1
        out.append(merged)
    return out


def _peak_rss_mib(host):
    """Peak resident set (MiB) of the host process so far (VmHWM)."""
    try:
        with open(f"/proc/{host.proc.pid}/status") as handle:
            for line in handle:
                if line.startswith("VmHWM:"):
                    return int(line.split()[1]) / 1024.0
    except (OSError, AttributeError, ValueError):
        pass
    return None


def _mesh_view(mesh):
    keys = ("nodes", "elements", "thin_layers", "aspect_ratio_max", "aspect_ratio_mean", "dihedral_min_deg", "dihedral_max_deg", "scaled_jacobian_min", "minimum_altitude_m",
            "aspect_histogram", "minimum_edge_m", "maximum_edge_m", "hash")
    return {k: mesh.get(k) for k in keys}


def _run_once(exe, base, ids, design, case, zone, workdir, *, tag="local", compute="auto", deadline=None, span=None, doubled=False,
              layers=None, timeout=None, gpu_slots=None):
    """One attempt at one zone of one load case: parent shell solve with the pad / sleeve fixture, three refined local T10 solves, the SCL grid plus the union of
    the per-level hotspot projections, the verdict. Returns the full record (tables included). ``doubled``: this is the single allowed re-run
    with twice the span after an SCL fell in a tetrahedron of the cut."""
    import certification as C
    from evaluator import Evaluator, LEVELS
    from labclient import LabHost, LabError
    from local_verification import configure_fixture, MODEL
    timeout = timeout or SOLVE_TIMEOUT_S
    family, lateral = ids["family"], case == "lateral"
    key = "lateral" if lateral else "static"
    ladder = tuple(layers or LAYERS)
    cut = d_cut(design, family)
    span = float(span or span_for(design, family, zone))
    window = admitted_x(zone, span, cut)
    limit = allowable()
    record = {"zone": zone, "case": case, "span_m": span, "d_cut_m": cut, "admitted_x_m": list(window), "policy": POLICY["name"], "policy_hash": policy_hash(),
              "layers": list(ladder), "thin_wall": dict(THIN_WALL), "doubled_span": doubled, "levels": [], "limit_Pa": limit}
    project = C.private_project(base, workdir, f"{tag}-{zone}-{case}{'-x2' if doubled else ''}")
    import time
    began = time.monotonic()
    try:
        with LabHost(exe, project, f"{tag}-{zone}-{case}", request_timeout=timeout + 60, solve_timeout=timeout, compute=compute, deadline=deadline, gpu_slots=gpu_slots) as host:
            ev = Evaluator(host, ids, session_timeout=SESSION_TIMEOUT_S)
            ev._set_parameters(design)
            ev._configure(ids[key + "_study"], LEVELS["F3"])
            configure_fixture(host, ids, design, key)
            host.call("structural.study.set", id=ids[key + "_study"], size=POLICY["mesh"]["parent_shell_size_m"])
            parent = host.solve(ids[key + "_study"])
            record["parent"] = {k: parent.get(k) for k in ("id", "dofs", "elements", "maximum_displacement_m", "maximum_von_mises_Pa", "residual", "warnings")}
            local = host.call("structural.study.set", version=1, type=0, iterations=ITERATIONS, modes=3, size=CUT_FLOOR_M, minimum_size=1e-7, tolerance=1e-8,
                              element_order=2, preconditioner=4, name=f"{case} {zone} local")["result_id"]
            region = host.call("structural.region.set", study=local, part=ids["part"], material=ids["structural_material"], temperature=293.15)["result_id"]
            begin, end = ((0.0, span / P.BOOM_LENGTH_M) if zone == "support_zone" else (1 - span / P.BOOM_LENGTH_M, 1.0))
            sub = host.call("structural.submodel.set", study=local, region=region, global_study=ids[key + "_study"], global_region=ids[key + "_region"],
                            begin=begin, end=end, mapping_tolerance=1e-8, cut_policy=0, name=zone + " cut study")["result_id"]
            if zone == "load_introduction":
                for spec in P.load_specs(family, design, lateral):
                    reference = (P.BOOM_LENGTH_M, spec["py"], spec["pz"])
                    spec.update(px=P.BOOM_LENGTH_M - PAD_M / 2, hx=PAD_M / 2 + P.EPS_M)
                    load = host.call("structural.load.set", study=local, region=region, **spec)["result_id"]
                    host.call("structural.boundary.set", source=load, kind=1, surface=0, ox=reference[0], oy=reference[1], oz=reference[2],
                              zone=P.section_extent_m(design), provenance=MODEL)
            else:
                bc = host.call("structural.bc.set", study=local, region=region, selector=4, axis=0, px=PAD_M / 2, hx=PAD_M / 2 + P.EPS_M, hy=1, hz=1, mask=7, tolerance=1e-6)["result_id"]
                host.call("structural.boundary.set", source=bc, kind=6, zone=P.section_extent_m(design), provenance=MODEL)
            window_lo, window_hi = window
            result_ids, hot_points = [], []
            sections = section_planes(family, design, zone, window)
            flat_axial = near_zone_extent(family, design, zone, window)
            record["flat_axial"] = flat_axial
            for n in ladder:
                began_level = time.monotonic()
                host.call("structural.study.set", id=local, thin_layers=n, thin_growth=THIN_WALL["growth"], thin_min=THIN_WALL["min_factor"], thin_max=THIN_WALL["max_factor"],
                          thin_flat_axial=flat_axial, thin_flat_plane=THIN_WALL["flat_plane"])
                mesh = host.data("structural.mesh.inspect", id=local)
                solved = host.call("structural.submodel.solve", id=sub, compute=compute, timeout_s=timeout, _timeout=timeout + 30, **{"global": parent["id"]})["data"]
                result_ids.append(solved["id"])
                found = host.data("structural.result.region", id=solved["id"], lo=[window_lo, -1, -1], hi=[window_hi, 1, 1], axis=3, statistic=0)
                point = found.get("region", {}).get("maximum_position_m")
                hot_points.append(point)
                equilibrium = [section_equilibrium(host, solved["id"], family, design, case, x) for x in sections]
                record["levels"].append({"layers": n, "result_id": solved["id"], "elements": solved.get("elements"), "nodes": solved.get("nodes"), "dofs": solved.get("dofs"),
                                         "nonzeros": solved.get("nonzeros"), "hotspot_position_m": point, "hotspot_vm_Pa": found.get("region", {}).get("maximum_Pa"),
                                         "raw_peak_Pa": solved.get("maximum_von_mises_Pa"), "iterations": solved.get("iterations"), "residual": solved.get("residual"),
                                         "seconds": time.monotonic() - began_level, "peak_rss_MiB": _peak_rss_mib(host), "memory_estimate_bytes": solved.get("memory_estimate_bytes"),
                                         "memory_budget_bytes": solved.get("memory_budget_bytes"), "mesh": _mesh_view(mesh), "section_equilibrium": equilibrium})
            record["section_planes_m"] = sections
            record["section_convergence"] = section_convergence(record["levels"])
            lines = grid(family, design, zone)
            lines += [project_hotspot(family, design, zone, p, (window_lo, window_hi)) for p in hot_points if p]
            lines = unique_lines(lines)
            quality = mesh_quality(host, result_ids, lines, max(w["thickness"] for w in walls(family, design)))
            for level, item in zip(record["levels"], quality):
                level["quality"] = item
            quality_problem = any(item["below_near_threshold_near"] or item["below_far_threshold"] for item in quality)
            record["quality_problem"] = quality_problem
            pairs, transfer = evaluate_lines(host, result_ids, lines, POLICY["mesh"]["relative_tolerance"])
            records = [scl_record(line, item, (window_lo, window_hi), limit) for line, item in pairs]
            gate, details = transfer_gate(transfer)
            record["transfer"] = dict(details, gate=gate)
            record["scls"] = records
            problem = cut_problem(records)
            record["cut_problem"] = problem
    except (LabError, ValueError, KeyError) as err:
        record.update(status=C.UNVERIFIED, reason="LOCAL_RUN_FAILED", error=str(err)[:400], seconds=time.monotonic() - began)
        return record
    record["verdict"] = zone_verdict(records, gate, limit, cut_problem=problem, quality_problem=quality_problem)
    record["status"], record["reason"] = record["verdict"]["status"], record["verdict"]["reason"]
    record["seconds"] = time.monotonic() - began
    return record


def run_zone(exe, base, ids, design, case, zone, workdir, **kwargs):
    """One zone of one load case with the single allowed enlargement: if an admitted SCL has a piece in a tetrahedron that owns a node of the cut (at any
    level), the zone is run again ONCE with twice the span; the rule does not depend on which SCL governs. If it persists the zone is UNVERIFIED
    (SCL_IN_CUT_ZONE). A re-run is never repeated."""
    record = _run_once(exe, base, ids, design, case, zone, workdir, **kwargs)
    if record.get("cut_problem") and not kwargs.get("doubled"):
        again = _run_once(exe, base, ids, design, case, zone, workdir, **dict(kwargs, span=2 * record["span_m"], doubled=True))
        again["first_attempt"] = {"span_m": record["span_m"], "cut_problem": True, "status": record.get("status"), "reason": record.get("reason")}
        return again
    return record


def local_gates(runner, workers=2):
    """Run both zones for both load cases (``runner(zone, case)`` returns a zone record) and aggregate per zone: FAIL if any case FAILs, PASS if every case
    PASSes, otherwise UNVERIFIED. Returns {zone: {status, reason, cases: {case: record}}}."""
    import certification as C
    from concurrent.futures import ThreadPoolExecutor
    jobs = [(zone, case) for zone in ZONES for case in ("vertical", "lateral")]

    def one(job):
        try:
            return runner(*job)
        except TimeoutError:
            return {"zone": job[0], "case": job[1], "status": C.UNVERIFIED, "reason": "CAMPAIGN_TIME_BUDGET"}
    with ThreadPoolExecutor(max_workers=max(1, workers)) as pool:
        records = list(pool.map(one, jobs))
    out = {zone: {"cases": {}} for zone in ZONES}
    for (zone, case), record in zip(jobs, records):
        out[zone]["cases"][case] = record
    for zone, item in out.items():
        statuses = [r["status"] for r in item["cases"].values()]
        item["status"] = C.FAIL if C.FAIL in statuses else C.PASS if all(x == C.PASS for x in statuses) else C.UNVERIFIED
        item["reason"] = "; ".join(f"{case}: {r.get('reason')}" for case, r in item["cases"].items() if r["status"] != C.PASS) or "ALL_CASES_PASS"
    return out
