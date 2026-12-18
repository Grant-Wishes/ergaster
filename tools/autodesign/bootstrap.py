"""Build a family's base project (.lab) and record the stable IDs workers will need.

Geometry comes from a console script (the lab's own grammar); every structural record is
then created through the Engineering API with named fields, committed and saved, so that
worker sessions can open a fresh draft and only edit parameters / study settings.
"""
import json
import subprocess
from pathlib import Path

from labclient import LabHost, LabError
import problem as P


def build_geometry(exe, family, out_dir):
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    lab = out_dir / f"{family.key}-geometry.lab"
    script = out_dir / f"{family.key}-geometry.labscript"
    lines = family.script() + ["commit", f'save "{lab}"']
    script.write_text("\n".join(lines) + "\n")
    result = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"geometry script failed for {family.key}:\n{result.stdout[-800:]}")
    return lab


def default_design(family):
    """Defaults used when the geometry script builds the part (see the family scripts)."""
    return {"box": dict(W=40, H=30, tw=3, tf=3), "ibeam": dict(bf=40, H=40, tw=3, tf=3),
            "channel": dict(bf=30, H=40, tw=3, tf=3)}[family.key]


def bootstrap(exe, family, out_dir):
    """Create `<family>-base.lab` (+ `<family>-map.json`). Returns the ID map."""
    out_dir = Path(out_dir)
    geometry = build_geometry(exe, family, out_dir)
    base = out_dir / f"{family.key}-base.lab"
    if base.exists():
        subprocess.run(["rm", "-rf", str(base), str(base) + ".writer.lock"], check=True)
    subprocess.run(["cp", "-R", str(geometry), str(base)], check=True)
    with LabHost(exe, base, f"bootstrap-{family.key}") as host:
        host.open_session(f"Bootstrap {family.title} structural records")
        host.call("draft.create")
        # Parameter IDs are discovered, never assumed.
        params = {}
        offset = 0
        while True:
            page = host.data("parameter.list", offset=offset, limit=64)
            for item in page["items"]:
                params[item["name"]] = item["id"]
            offset += len(page["items"])
            if offset >= page["total"] or not page["items"]:
                break
        missing = [n for n in ["L"] + family.names() if n not in params]
        if missing:
            raise RuntimeError(f"parameters missing after geometry build: {missing}")
        parts = host.data("part.list")["items"]
        part = parts[0]["id"]

        material = host.call("material.set", name="Aluminium 6061-T6 (typical handbook, synthetic)",
                             density=P.DENSITY)["result_id"]
        structural_material = host.call(
            "structural.material.set", material=material, version=1, young=P.YOUNG,
            poisson=P.POISSON, expansion=23.6e-6, reference_temperature=293.15,
            provenance="Typical handbook values; synthetic example, not certified design data")["result_id"]

        section = host.call("structural.section.set", family={"box": 1, "ibeam": 2, "channel": 3}[family.key],
                            name=family.title, width=.04, height=.04, web=.003, flange=.003,
                            width_parameter=params["W" if family.key == "box" else "bf"],
                            height_parameter=params["H"], web_parameter=params["tw"],
                            flange_parameter=params["tf"])["result_id"]

        def study(name, kind, modes):
            return host.call("structural.study.set", version=1, type=kind, iterations=40000, modes=modes,
                             refinement=0, size=0.03, minimum_size=1e-7, tolerance=1e-8, name=name,
                             element_order=2, preconditioner=4, idealization=2 if kind == 3 else 0)["result_id"]

        static = study("Boom static vertical tip load", 0, 3)
        lateral = study("Boom static lateral tip load", 0, 3)
        modal = study("Boom modal", 1, 3)
        buckling = study("Shell buckling vertical reference load", 3, 1)
        buckling_lateral = study("Shell buckling lateral reference load", 3, 1)
        ids = {"section": section, "buckling_study": buckling, "buckling_lateral_study": buckling_lateral, "family": family.key, "part": part, "parameters": params, "material": material,
               "structural_material": structural_material, "static_study": static,
               "lateral_study": lateral, "modal_study": modal}
        for key, study_id in (("static", static), ("lateral", lateral), ("modal", modal), ("buckling", buckling), ("buckling_lateral", buckling_lateral)):
            region = host.call("structural.region.set", study=study_id, part=part,
                               material=structural_material, temperature=293.15)["result_id"]
            clamp = host.call("structural.bc.set", study=study_id, region=region, selector=1, axis=0,
                              coordinate=0.0, tolerance=1e-6, mask=63 if key.startswith("buckling") else 7)["result_id"]
            ids[f"{key}_region"], ids[f"{key}_clamp"] = region, clamp
            ids[f"{key}_idealization"] = host.call("structural.idealization.set", region=region, section=section,
                                                   length=P.BOOM_LENGTH_M, length_parameter=params["L"],
                                                   ax=1, yy=1, oy=.015 if family.key == "channel" else 0)["result_id"]
            lateral_case = key in ("lateral", "buckling_lateral")
            if key != "modal":
                ids[f"{key}_loads"] = [host.call("structural.load.set", study=study_id, region=region, **spec)["result_id"]
                                       for spec in P.load_specs(family.key, default_design(family), lateral_case)]
        ids["tip_load"] = ids["static_loads"][0]
        ids["lateral_load"] = ids["lateral_loads"][0]
        diff = host.data("draft.diff")
        committed = host.call("draft.commit")
        host.call("project.save")
        ids["records_created"] = diff.get("total", None)
        ids["committed_revision"] = committed.get("current_revision")
    (out_dir / f"{family.key}-map.json").write_text(json.dumps(ids, indent=1))
    return ids, base


def load_map(out_dir, family):
    return json.loads((Path(out_dir) / f"{family.key}-map.json").read_text())
