"""Phase 22 engineering boundaries (the pad / sleeve fixture) and the state of a design from its global chain and its local zones (Phase 23E).

The campaign ``verified`` / GLOBAL_PASS denotes the GLOBAL chain only; a COMPLETE_PASS also needs both local zones (local_stress.py) to PASS.
No mode is removed merely because its spatial participation is local.
"""
import problem as P

MODEL = "phase22-10mm-remote-pad-and-sleeve-v1"


def configure_fixture(host, ids, design, key, *, solid=False, pad_m=.01):
    """Finite shear-wall pad and prescribed rigid sleeve, in world SI coordinates.

    The pad distributes force and moment by continuum measure. Its reference lies
    at the original end station; its moment is explicitly zero about that point.
    The sleeve fixes the first pad_m of the member. No hardware contact is claimed.
    """
    if not (0 < pad_m < P.BOOM_LENGTH_M / 4):
        raise ValueError("bounded pad length required")
    boundary_by_source = {v["source"]: v["id"] for v in host.data("structural.boundary.list", limit=64)["items"]}
    def set_boundary(source, **values):
        prior = boundary_by_source.get(str(source))
        return host.call("structural.boundary.set", **({"id": prior} if prior else {}), source=source,
                         zone=P.section_extent_m(design), provenance=MODEL, **values)["result_id"]
    lateral = key in ("lateral", "buckling_lateral")
    for source, spec in zip(ids.get(key + "_loads", []), P.load_specs(ids["family"], design, lateral)):
        reference = (P.BOOM_LENGTH_M, spec["py"], spec["pz"])
        spec.update(px=P.BOOM_LENGTH_M - pad_m / 2, hx=pad_m / 2 + P.EPS_M)
        host.call("structural.load.set", id=source, **spec)
        set_boundary(source, kind=1, surface=0 if solid else 1,
                     ox=reference[0], oy=reference[1], oz=reference[2], mx=0, my=0, mz=0)
    support = ids[key + "_clamp"]
    host.call("structural.bc.set", id=support, selector=4, axis=0, px=pad_m / 2, py=0, pz=0,
              hx=pad_m / 2 + P.EPS_M, hy=1, hz=1, mask=7 if solid else 63)
    set_boundary(support, kind=6, surface=0, ox=0, oy=0, oz=0, mx=0, my=0, mz=0)
    return MODEL


GATE_STATES = ("PASS", "FAIL", "UNVERIFIED")
DESIGN_STATES = ("INFEASIBLE", "UNVERIFIED", "GLOBAL_PASS_LOCAL_UNVERIFIED", "COMPLETE_PASS")
LOCAL_GATES = ("support_zone", "load_introduction")


def certificate(global_status, support_status="UNVERIFIED", load_status="UNVERIFIED", *, required_local=LOCAL_GATES):
    """The state of a design from the status of its global chain and of its two local zones (each PASS / FAIL / UNVERIFIED).

    INFEASIBLE: any gate FAIL, global or local (a violation established by the evidence of that gate).
    UNVERIFIED: no FAIL, and the global chain is not PASS (evidence missing or untrustworthy on a global gate).
    GLOBAL_PASS_LOCAL_UNVERIFIED: the global chain PASS and at least one required local zone not PASS (not run, UNVERIFIED).
    COMPLETE_PASS: the global chain and every required local zone PASS.
    An unresolved local zone is never waived: it never lets a design be COMPLETE_PASS, and it never makes a global PASS INFEASIBLE."""
    gates = {"global_structure": global_status, "support_zone": support_status, "load_introduction": load_status}
    required_local = tuple(required_local)
    if (not required_local or len(set(required_local)) != len(required_local) or not set(required_local) <= set(LOCAL_GATES)
            or any(v not in GATE_STATES for v in gates.values())):
        raise ValueError("known local gates and PASS/FAIL/UNVERIFIED statuses required")
    local = [gates[name] for name in required_local]
    if global_status == "FAIL" or any(v == "FAIL" for v in local):
        status = "INFEASIBLE"
    elif global_status != "PASS":
        status = "UNVERIFIED"
    elif all(v == "PASS" for v in local):
        status = "COMPLETE_PASS"
    else:
        status = "GLOBAL_PASS_LOCAL_UNVERIFIED"
    return {"status": status, "gates": gates, "required_local_gates": list(required_local),
            "scope": "the configured global chain and the required local zones of the nominal design; no unresolved required zone is waived",
            "complete_verified": status == "COMPLETE_PASS"}
