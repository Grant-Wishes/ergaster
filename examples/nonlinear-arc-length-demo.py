#!/usr/bin/env python3
"""Build (and optionally solve) the arc-length demo project of Phase 23H-close.

    python3 examples/nonlinear-arc-length-demo.py [--exe build/release/labctl] [--out examples/nonlinear-arc-length-demo.lab] [--solve] [--store DIR]

The project holds two parts and nine structural studies; every study is a shell study, solved on the CPU:

  Strip (steel, 1 m x 20 mm x 2 mm, cantilever, dead axial end force, reference load = the Euler load 6.5797 N)
    1 "Strip perfect, arc length, both secondary branches"   SIMPLE_BIFURCATION at the Euler load, the + and - post-buckling branches (stable)
    2 "Strip perfect, arc length, fundamental path only"     the straight path goes on beyond the bifurcation with one negative eigenvalue (UNSTABLE)
    3 "Strip imperfect (lateral tip force 0.1 %)"            a smooth path through the knee: no critical point, every increment STABLE
  Box 139.104 g (aluminium, W 25, H 51.4, tw = tf = 1.4 mm, L 250 mm, clamped, 1000 N reference tip load, 5 mm shell mesh = the F3 level)
    4 "Box lateral tip load, arc length"                     no critical point up to 1.5 x the linear factor: a smooth near-neutral plateau
    5 "Box vertical tip load, arc length"                    the same for the vertical load
    6 "Box axial compression (control case), arc length"     local buckling of the webs near the loaded end: a CLUSTER of two critical points 4 % apart
    7-9 linear buckling of the three load cases              the factors the nonlinear paths are compared with (2.936, 15.254, 29.493 at 5 mm)

Phase 24C adds the Assistant's data: two TASKS on the Box, "the thinnest wall with a buckling factor of at least 3" in every load case and in the two tip-load cases (tw and tf move together from 1.0 to 2.0 mm in
steps of 0.02 mm, the objective is the mass, the constraints are the buckling requirements), and their RUNS by the deterministic engine of the core: a baseline attempt, the points the search chose, the verdicts of
every requirement at each of them with their confidence and scope. The task over every load case ends without a proposal and says why: in the axial compression case the critical mode is at the load introduction,
the verification does not identify it, and the core never calls a point admissible on a verdict that is UNDETERMINED. The task over the two tip-load cases ends with a proposal, saved as a variant and waiting for
a decision. The runs take about three hours (three four-level refinement studies of shell meshes per point, side by side); `--no-task` builds the project without them in seconds, and `--resume` runs the tasks of an
existing project that have not run yet (the checked-in project was produced in two such invocations: the engine is deterministic, so the order does not change a number).

Phase 25A does not change that project (the Assistant test of the window counts its two runs, and the window is not part of that phase): it adds to a COPY of it, `examples/nonlinear-arc-length-demo-25a.lab`, the guided axial
case with its requirement and task, the plastic record, the elastoplastic collapse studies, their mesh studies and the requirements "collapse load factor at least 3", the task over the collapse of the lateral case, and
the results of the mesh studies kept in the project (docs/NONLINEAR_ARC_LENGTH_DEMO.md). In this order, each step in the background for hours:

    python3 examples/nonlinear-arc-length-demo.py --phase25a                              # copies the Phase 24 project, adds the studies, requirements and tasks, runs and keeps the mesh studies of the baseline and of the 1.6 mm variant
    python3 examples/nonlinear-arc-length-demo.py --resume --only collapse-lateral,axial-guided --parallel 3   # the two tasks (45 minutes and two hours)
    python3 examples/nonlinear-arc-length-demo.py --keep-proposal                         # the mesh studies on the proposal of Phase 24C (the 1.44 mm wall)

and the `base_hash` of the TASK_RUN lines 97 and 98 re-stamped to the hash that `build/release/test_demo_hashes examples/nonlinear-arc-length-demo-25a.lab` recomputes (docs/PHASE25A_REPORT.md, 0.4).

Solving everything takes about two minutes on one core. Nothing here is a certification: it is a demonstration of the nonlinear tools.
"""
import argparse
import json
import math
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402
import problem as P                        # noqa: E402

GEOMETRY = """begin
part.create "Strip"
param.set 1 L length "1000 mm"
param.set 1 b length "20 mm"
param.set 1 t length "2 mm"
sketch.create 1 YZ "Strip section"
sketch.rect 5 "-b/2" "-t/2" "b" "t"
feature.extrude 5 L "Strip"
part.create "Box 139.104 g"
param.set 8 L length "250 mm"
param.set 8 W length "25 mm"
param.set 8 H length "51.4 mm"
param.set 8 tw length "1.4 mm"
param.set 8 tf length "1.4 mm"
sketch.create 8 YZ "Box section"
sketch.rect 14 "-W/2" "-H/2" "W" "H"
sketch.rect 14 "-W/2+tw" "-H/2+tf" "W-2*tw" "H-2*tf"
feature.extrude 14 L "Boom"
commit
save "{path}"
"""

BOX = {"W": 25.0, "H": 51.4, "tw": 1.4, "tf": 1.4}
# Linear buckling factors of the 5 mm shell mesh (computed by this script's studies 7-9 and by the Phase 23H-close exploration).
BOX_FACTORS = {"lateral": 2.935984, "vertical": 15.254463, "axial": 29.493058}
NONLINEAR = dict(geometric=1, iterations=30, increments=2000, line_search=1, initial_step=.1, minimum_step=1e-5, maximum_step=.25,
                 force_tolerance=1e-7, displacement_tolerance=1e-8, solver=0, stability_policy=0, critical_tolerance=1e-3, direct_memory_mb=1024)


def study(host, name, kind, modes=1, size=.01):
    return host.call("structural.study.set", version=1, type=kind, iterations=40000, modes=modes, refinement=0, size=size, minimum_size=1e-7,
                     tolerance=1e-8, name=name, element_order=2, preconditioner=4, idealization=2)["result_id"]


def add_requirements(host, box_part, box, alu_material, made):
    """Phase 24B: requirements, the verification studies that carry their convergence evidence, and a variant, on the Box 139.104 g.

    1. Buckling factor at least 3, one requirement per load case (the linear buckling studies: a session admits eight experiments, two ladders of four levels, so a requirement that names one
       case can be judged by a session of its own; a requirement may also name several cases, and then the worst one decides). The lateral case is 2.94: the baseline does NOT meet it,
       which is the point of the example.
    2. The nominal stress at the support at most the allowable, yield / 1.5 of a strength-reference material (a second structural material of the same aluminium that no study uses, so
       that no existing solve changes), in the vertical load case.
    3. Mass at most 150 g: the 139.104 g baseline meets it, the 1.6 mm variant (158 g) does not.
    Variant "Box 1.6 mm walls": tw = tf = 1.6 mm. A variant shares loads, supports, mesh and study settings with the baseline; only CAD parameters differ."""
    titles = {title: sid for title, sid in made}
    lateral = titles["Box 139.104 g lateral tip load, linear buckling"]
    vertical = titles["Box 139.104 g vertical tip load, linear buckling"]
    axial = titles["Box 139.104 g axial compression, linear buckling"]
    static = titles["Box 139.104 g vertical tip load, linear static"]
    start, count, _ = P.buckling_ladder(BOX)
    evidence = {}
    for label, sid in (("lateral", lateral), ("vertical", vertical), ("axial", axial)):
        evidence[label] = host.call("verification.study.set", version=1, target=sid, source="0", domain=0, kind=0, levels=count, metric=6, initial=start, ratio=2.0, duration=1,
                                    absolute_tolerance=1e-9, relative_tolerance=.03, name=f"Box buckling factor, {label} case: mesh study")["result_id"]
    free = P.certified_regions(BOX)["free_field"]
    stress = host.call("verification.study.set", version=1, target=static, source="0", domain=0, kind=0, levels=3, metric=10, initial=.01, ratio=2.0, duration=1, absolute_tolerance=1e-9,
                       relative_tolerance=.03, axis=0, statistic=3, percentile=95.0, x0=free[0][0], y0=free[0][1], z0=free[0][2], x1=free[1][0], y1=free[1][1], z1=free[1][2],
                       name="Box nominal support stress, vertical case: mesh study")["result_id"]
    strength = host.call("structural.material.set", material=alu_material, version=1, young=P.YOUNG, poisson=P.POISSON, expansion=23.6e-6, reference_temperature=293.15,
                         provenance="Strength reference, Al 6061-T6 yield 276 MPa (synthetic); no study uses it")["result_id"]
    host.call("structural.plastic.set", material=strength, hardening=0, plastic_limit=.1, heat_fraction=.9, **{"yield": P.YIELD})
    buckling = []
    for label, case_study, title in (("lateral", lateral, "lateral tip load"), ("vertical", vertical, "vertical tip load"), ("axial", axial, "axial compression")):
        buckling.append(host.call("requirement.set", version=1, quantity=2, qualifier=0, sense=1, limit_source=0, limit=3.0, unit="", count=1, study=[case_study], evidence=[evidence[label]],
                                  target=box_part, name=f"Buckling factor at least 3, {title}")["result_id"])
    host.call("requirement.set", version=1, quantity=0, qualifier=0, sense=0, limit_source=1, limit_material=strength, limit_property=1, safety_factor=P.SAFETY_FACTOR, unit="MPa", axis=0,
              count=1, study=[static], evidence=[stress], target=box_part, name="Nominal stress at the support at most the allowable (yield / 1.5)")
    host.call("requirement.set", version=1, quantity=5, qualifier=0, sense=0, limit_source=0, limit=0.15, unit="g", count=0, target=box_part, name="Mass at most 150 g")
    host.call("variant.set", version=1, count=2, parameter=[box["tw"], box["tf"]], expression=["1.6 mm", "1.6 mm"], name="Box 1.6 mm walls",
              note="Thicker walls: the lateral buckling factor rises above 3, the mass rises above 150 g")
    return buckling


LATERAL, VERTICAL, AXIAL = "Buckling factor at least 3, lateral tip load", "Buckling factor at least 3, vertical tip load", "Buckling factor at least 3, axial compression"
AXIAL_GUIDED = "Buckling factor at least 3, axial compression (loaded end guided)"
COLLAPSE_LATERAL, COLLAPSE_VERTICAL = "Collapse load factor at least 3, lateral tip load", "Collapse load factor at least 3, vertical tip load"
TASKS = (
    {"key": "", "name": "Thinnest wall of the Box with a buckling factor of at least 3 in every load case", "requirements": (LATERAL, VERTICAL, AXIAL), "workers": 3},
    {"key": "tip-loads", "name": "Thinnest wall of the Box with a buckling factor of at least 3 in the two tip-load cases", "requirements": (LATERAL, VERTICAL), "workers": 2},
    # Phase 25A (D): the same question asked of the collapse of the elastoplastic shell instead of the linear buckling factor, in the load case in which the two differ (the lateral tip load)
    {"key": "collapse-lateral", "name": "Thinnest wall of the Box with a collapse load factor of at least 3 in the lateral tip-load case", "requirements": (COLLAPSE_LATERAL,), "workers": 1, "phase": "25A"},
    # Phase 25A (0.3): the axial case modelled with the loaded section held in y and z (docs/AXIAL_COMPRESSION_DIAGNOSIS.md section 4), so that its critical mode is the plate mode of the walls and a verdict is possible
    {"key": "axial-guided", "name": "Thinnest wall of the Box with a buckling factor of at least 3 in every load case, guided end", "requirements": (LATERAL, VERTICAL, AXIAL_GUIDED), "workers": 3, "phase": "25A"},
)


PHASE25A_KEYS = tuple(spec["key"] for spec in TASKS if spec.get("phase") == "25A")


def create_tasks(host, box, requirements, existing=(), phase=None):
    """The tasks of the demo, in the open draft: tw and tf are ONE decision variable, thicker is safer for buckling, the objective is the mass. `requirements`: name -> ID. `phase`: None creates the tasks
    of Phases 24C, "25A" those of Phase 25A."""
    for spec in TASKS:
        if spec["name"] in existing or spec.get("phase") != phase:
            continue
        assert len(spec["name"].encode()) <= 95, spec["name"]   # the core truncates a longer name, and the task is then not found by its name
        host.call("task.set", name=spec["name"], sense="minimize", objective="mass", engine="local", max_evaluations=24,
                  variables=[dict(parameters=[box["tw"], box["tf"]], lo="1.0 mm", hi="2.0 mm", step="0.02 mm", safer="up")], requirements=[requirements[name] for name in spec["requirements"]])


def build(exe, out):
    out = Path(out)
    if out.exists():
        subprocess.run(["rm", "-rf", str(out), str(out) + ".writer.lock"], check=True)
    with tempfile.TemporaryDirectory() as temp:
        script = Path(temp) / "geometry.labscript"
        script.write_text(GEOMETRY.format(path=out))
        subprocess.run([exe, "--script", str(script)], check=True, stdout=subprocess.DEVNULL)
    with LabHost(exe, out, "arc-length-demo", compute="cpu") as host:
        host.open_session("Build the arc-length demo project")
        host.call("draft.create")
        parts = {item["name"]: item["id"] for item in host.data("part.list")["items"]}
        all_params = host.data("parameter.list", limit=64)["items"]
        # parameters are listed with their part: group by order of creation (strip: L b t, box: L W H tw tf)
        strip_ids = [i["id"] for i in all_params[:3]]
        box_ids = [i["id"] for i in all_params[3:8]]
        strip = dict(zip(("L", "b", "t"), strip_ids))
        box = dict(zip(("L", "W", "H", "tw", "tf"), box_ids))
        steel = host.call("material.set", name="Steel (generic, synthetic)", density=7850)["result_id"]
        steel_s = host.call("structural.material.set", material=steel, version=1, young=200e9, poisson=.3, expansion=12e-6, reference_temperature=293.15,
                            provenance="Generic handbook values; demonstration, not design data")["result_id"]
        alu = host.call("material.set", name="Aluminium 6061-T6 (typical handbook, synthetic)", density=P.DENSITY)["result_id"]
        alu_s = host.call("structural.material.set", material=alu, version=1, young=P.YOUNG, poisson=P.POISSON, expansion=23.6e-6, reference_temperature=293.15,
                          provenance="Typical handbook values; synthetic example, not certified design data")["result_id"]
        strip_section = host.call("structural.section.set", family=0, name="Strip section", width=.02, height=.002, web=0, flange=0,
                                  width_parameter=strip["b"], height_parameter=strip["t"])["result_id"]
        box_section = host.call("structural.section.set", family=1, name="Box 139.104 g section", width=.025, height=.0514, web=.0014, flange=.0014,
                                width_parameter=box["W"], height_parameter=box["H"], web_parameter=box["tw"], flange_parameter=box["tf"])["result_id"]
        euler = math.pi ** 2 * 200e9 * (.02 * .002 ** 3 / 12) / (4 * 1.0 ** 2)
        made = []

        def region_of(study_id, part, material, section, length, length_parameter, lateral_axis=False):
            region = host.call("structural.region.set", study=study_id, part=part, material=material, temperature=293.15)["result_id"]
            host.call("structural.idealization.set", region=region, section=section, length=length, length_parameter=length_parameter, ax=1, yy=1, ox=0, oy=0, oz=0)
            host.call("structural.bc.set", study=study_id, region=region, selector=1, axis=0, coordinate=0.0, tolerance=1e-6, mask=63)
            return region

        def strip_study(title, imperfection, switch):
            sid = study(host, title, 2, size=.0625)
            region = region_of(sid, parts["Strip"], steel_s, strip_section, 1.0, strip["L"])
            host.call("structural.load.set", study=sid, region=region, selector=1, axis=0, coordinate=1.0, tolerance=1e-6, type=6, x=-euler, y=0, z=imperfection * euler)
            host.call("structural.nonlinear.set", study=sid, control=1, arc_lambda_target=1.3, arc_branch_switch=switch, **NONLINEAR)
            made.append((title, sid))

        strip_study("Strip perfect, arc length, both secondary branches", 0.0, 3)
        strip_study("Strip perfect, arc length, fundamental path only", 0.0, 0)
        strip_study("Strip imperfect (lateral tip force 0.1 %)", 1e-3, 0)

        def box_study(title, case, kind, ratio=1.5):
            sid = study(host, title, kind, modes=6 if kind == 3 else 1, size=.005)
            region = region_of(sid, parts["Box 139.104 g"], alu_s, box_section, P.BOOM_LENGTH_M, box["L"])
            if case == "axial":
                host.call("structural.load.set", study=sid, region=region, selector=4, type=6, tolerance=1e-6, px=P.BOOM_LENGTH_M, py=0, pz=0, hx=1e-6,
                          hy=BOX["W"] * 5e-4 + 1e-7, hz=BOX["H"] * 5e-4 + 1e-7, x=-P.TIP_LOAD_N, y=0, z=0)
            else:
                for spec in P.load_specs("box", BOX, case == "lateral"):
                    host.call("structural.load.set", study=sid, region=region, **spec)
            if kind == 2:
                host.call("structural.nonlinear.set", study=sid, control=1, arc_lambda_target=round(ratio * BOX_FACTORS[case], 3), arc_initial=.002, arc_maximum=.1, **NONLINEAR)
            made.append((title, sid))
            return sid

        box_study("Box 139.104 g lateral tip load, arc length", "lateral", 2)
        box_study("Box 139.104 g vertical tip load, arc length", "vertical", 2, 1.6)
        box_study("Box 139.104 g axial compression (control case), arc length", "axial", 2, 1.5)
        box_study("Box 139.104 g lateral tip load, linear buckling", "lateral", 3)
        box_study("Box 139.104 g vertical tip load, linear buckling", "vertical", 3)
        box_study("Box 139.104 g axial compression, linear buckling", "axial", 3)
        # Phase 24B. What the user wants, as data: requirements with the evidence that backs them, and a variant. Nothing below changes a study that exists, so the nine solves above are untouched.
        static = box_study("Box 139.104 g vertical tip load, linear static", "vertical", 0)
        buckling = add_requirements(host, parts["Box 139.104 g"], box, alu, made)
        # Phase 24C. The tasks: tw and tf are ONE decision variable (the wall); thicker is safer for buckling; the grid 1.00 .. 2.00 mm step 0.02 mm (the evidence band of the ladders, +-1.5 %, is +-0.007 mm of wall)
        create_tasks(host, box, dict(zip((LATERAL, VERTICAL, AXIAL), buckling)))
        host.call("draft.commit")
        host.call("project.save")
    return made


def run_tasks(exe, out, examples=None, parallel=3, resume=False, only=None):
    """Phase 24C. Runs the tasks of the demo that have not run yet with the deterministic engine, one after the other, and saves the project with its journal after each. `examples`: a directory that receives
    real API responses (task.inspect while a run is in progress, the attempts, the proposal) for the handoff; the second task writes into a subdirectory named by its key."""
    import time
    results = {}
    with LabHost(exe, out, "arc-length-demo-task", compute="cpu", solve_timeout=3600, request_timeout=3600) as host:
        host.open_session("Create the tasks of the demo project", timeout=86400)
        if resume:                                                   # an existing project: create the tasks of Phases 24C it does not have yet
            parameters = {p["name"]: p["id"] for p in host.data("parameter.list", limit=64)["items"]}
            requirements = {r["name"]: r["id"] for r in host.data("requirement.list", limit=64)["items"]}
            existing = {t["name"] for t in host.data("task.list", limit=32)["items"]}
            host.call("draft.create")
            create_tasks(host, {"tw": parameters["tw"], "tf": parameters["tf"]}, requirements, existing)
            host.call("draft.commit")
            host.call("project.save")
        for spec in TASKS:
            listing = {t["name"]: t for t in host.data("task.list", limit=32)["items"]}
            if spec["name"] not in listing or listing[spec["name"]]["state"] != "DRAFT" or (only and spec["key"] not in only):
                continue
            task = listing[spec["name"]]["id"]
            directory = Path(examples) / spec["key"] if examples else None
            if directory:
                directory.mkdir(parents=True, exist_ok=True)
                (directory / "task.inspect.draft.json").write_text(json.dumps(host.data("task.inspect", id=task), indent=2))
            host.data("task.run", id=task, parallel=min(parallel, spec["workers"]))
            sampled = False
            while True:
                info = host.data("task.inspect", id=task)
                run = info["run"]
                print(f"{time.strftime('%H:%M:%S')} {spec['name'][-30:]}: {info['state']} attempts {run['attempts']} evaluations {run['evaluations']}", flush=True)
                if directory and info["state"] == "RUNNING" and run["attempts"] >= 2 and not sampled:
                    sampled = True
                    (directory / "task.inspect.running.json").write_text(json.dumps(info, indent=2))
                    (directory / "task.attempts.running.json").write_text(json.dumps(host.data("task.attempts", id=task, limit=16), indent=2))
                if info["state"] != "RUNNING":
                    break
                time.sleep(15)
            if directory:
                (directory / "task.inspect.done.json").write_text(json.dumps(info, indent=2))
                (directory / "task.attempts.done.json").write_text(json.dumps(host.data("task.attempts", id=task, limit=16), indent=2))
                (directory / "task.proposal.json").write_text(json.dumps(host.data("task.proposal", id=task), indent=2))
            host.call("project.save")
            results[spec["name"]] = info
    return results


PLASTIC_PROVENANCE = "Al 6061-T6: Fty 276 MPa, bilinear H 0.72 GPa from Ftu 310 MPa at 4.7 %; typical, synthetic"
COLLAPSE_LIMIT = 3.0   # the names of the two requirements below say "at least 3": COLLAPSE_LATERAL and COLLAPSE_VERTICAL


def _requirements(exe, out):
    with LabHost(exe, out, "arc-length-demo-25a-check", compute="cpu") as host:
        host.open_session("Phase 25A: is the project extended?")
        return host.data("requirement.list", limit=64)["items"]


def extend_phase25a(exe, out, store_results=True):
    """Phase 25A. Adds to an existing demo project, without changing any record that exists (every study, requirement, task and run of the earlier phases keeps its definition):

    1. 0.3, the axial compression case with the loaded section held (docs/AXIAL_COMPRESSION_DIAGNOSIS.md section 4): a linear buckling study of the same case with one more support, the plane x = L with y and z held
       (a guided end), its four level mesh study, the requirement "factor at least 3" on it, and a task over the three cases like the first one with this requirement instead of the free-end one.
    2. D, the collapse question: a structural material record of the same aluminium with a plastic record (yield 276 MPa, hardening 0.72 GPa, plastic strain limit 5 %), two arc-length studies with layered J2 shell
       plasticity (lateral and vertical tip load, stopping after the first critical point), their three level mesh studies on the collapse load factor (metric 12), and the requirement "collapse load factor at least 3".
    Then, in a session of their own, the mesh studies of the buckling and collapse requirements are run on the baseline (tw = tf = 1.4 mm) and committed, so that the project keeps their results and the requirements are
    judged from the store."""
    out = Path(out)
    if not out.exists():     # the Phase 24 demo stays as it is (the Assistant test of the window counts its two runs): the additions live in a copy of it
        shutil.copytree(ROOT / "examples/nonlinear-arc-length-demo.lab", out)
        for lock in (Path(str(out) + ".writer.lock"),):
            lock.unlink(missing_ok=True)
    elif any(r["name"] == COLLAPSE_LATERAL for r in _requirements(exe, out)):
        raise SystemExit(f"{out} already carries the Phase 25A additions")
    with LabHost(exe, out, "arc-length-demo-25a", compute="cpu", solve_timeout=7200, request_timeout=7200) as host:
        host.open_session("Phase 25A: the guided axial case and the collapse question", timeout=86400)
        host.call("draft.create")
        parts = {item["name"]: item["id"] for item in host.data("part.list")["items"]}
        box_part = parts["Box 139.104 g"]
        box = dict(zip(("L", "W", "H", "tw", "tf"), [i["id"] for i in host.data("parameter.list", limit=64)["items"][3:8]]))
        alu = next(m["id"] for m in host.data("material.list")["items"] if m["name"].startswith("Aluminium 6061-T6"))
        section = next(x["id"] for x in host.data("structural.section.list")["items"] if x["name"] == "Box 139.104 g section")
        elastic = next(m["id"] for m in host.data("structural.material.list")["items"] if m["material"] == alu and m["provenance"].startswith("Typical"))
        studies = {st["name"]: st["id"] for st in host.data("structural.study.list", limit=64)["items"]}
        start, count, _ = P.buckling_ladder(BOX)

        def region_of(study_id, material):
            region = host.call("structural.region.set", study=study_id, part=box_part, material=material, temperature=293.15)["result_id"]
            host.call("structural.idealization.set", region=region, section=section, length=P.BOOM_LENGTH_M, length_parameter=box["L"], ax=1, yy=1, ox=0, oy=0, oz=0)
            host.call("structural.bc.set", study=study_id, region=region, selector=1, axis=0, coordinate=0.0, tolerance=1e-6, mask=63)
            return region

        # 1. the axial case with the loaded section held
        guided = study(host, "Box 139.104 g axial compression (loaded end guided), linear buckling", 3, size=.005)
        region = region_of(guided, elastic)
        host.call("structural.load.set", study=guided, region=region, selector=4, type=6, tolerance=1e-6, px=P.BOOM_LENGTH_M, py=0, pz=0, hx=1e-6,
                  hy=BOX["W"] * 5e-4 + 1e-7, hz=BOX["H"] * 5e-4 + 1e-7, x=-P.TIP_LOAD_N, y=0, z=0)
        host.call("structural.bc.set", study=guided, region=region, selector=1, axis=0, coordinate=P.BOOM_LENGTH_M, tolerance=1e-6, mask=6)     # the plane x = L: y and z held, x free for the load
        guided_mesh = host.call("verification.study.set", version=1, target=guided, source="0", domain=0, kind=0, levels=count, metric=6, initial=start, ratio=2.0, duration=1, absolute_tolerance=1e-9,
                                relative_tolerance=.03, name="Box buckling factor, axial case with the loaded end guided: mesh study")["result_id"]
        axial_guided = host.call("requirement.set", version=1, quantity=2, qualifier=0, sense=1, limit_source=0, limit=3.0, unit="", count=1, study=[guided], evidence=[guided_mesh],
                                 target=box_part, name=AXIAL_GUIDED)["result_id"]
        # 2. the collapse question
        plastic = host.call("structural.material.set", material=alu, version=1, young=P.YOUNG, poisson=P.POISSON, expansion=23.6e-6, reference_temperature=293.15, provenance=PLASTIC_PROVENANCE)["result_id"]
        host.call("structural.plastic.set", material=plastic, hardening=0.72e9, plastic_limit=.05, heat_fraction=0, **{"yield": P.YIELD})
        collapse, ladders, requirements = {}, {}, {}
        for case, title, target in (("lateral", "lateral tip load", 6.0), ("vertical", "vertical tip load", 10.0)):
            sid = study(host, f"Box 139.104 g {title}, elastoplastic collapse (arc length)", 2, size=.01)
            region = region_of(sid, plastic)
            for spec in P.load_specs("box", BOX, case == "lateral"):
                host.call("structural.load.set", study=sid, region=region, **spec)
            host.call("structural.nonlinear.set", study=sid, control=1, arc_lambda_target=target, arc_initial=.002, arc_maximum=.05, arc_load_scale=target, arc_max_critical=1,
                      **dict(NONLINEAR, increments=3000, shell_layers=11))
            collapse[case] = sid
            ladders[case] = host.call("verification.study.set", version=1, target=sid, source="0", domain=0, kind=0, levels=3, metric=12, initial=.01, ratio=2.0, duration=1, absolute_tolerance=1e-12,
                                      relative_tolerance=.03, name=f"Box collapse load factor, {case} case: mesh study")["result_id"]
            requirements[case] = host.call("requirement.set", version=1, quantity=6, qualifier=0, sense=1, limit_source=0, limit=COLLAPSE_LIMIT, unit="", count=1, study=[sid], evidence=[ladders[case]],
                                           target=box_part, name=f"Collapse load factor at least {COLLAPSE_LIMIT:g}, {title}")["result_id"]
        names = {r["name"]: r["id"] for r in host.data("requirement.list", limit=64)["items"]}
        create_tasks(host, box, names, phase="25A")
        host.call("draft.commit")
        host.call("project.save")
        names = {r["name"]: r["id"] for r in host.data("requirement.list", limit=64)["items"]}
    made = {"axial_guided": axial_guided, "collapse": collapse, "ladders": ladders, "requirements": requirements}
    if store_results:
        keep_phase25a_results(exe, out)
    return made


def keep_phase25a_results(exe, out, only=None, proposal_only=False):
    # the mesh studies on the baseline, one session each (a session admits eight experiments), committed: the project keeps the results. Then the two that decide the question on the variants that exist: the
    # proposal of the task over the two tip-load cases (the wall that meets "buckling factor at least 3" in the lateral case) and the 1.6 mm variant of Phase 24B.
    with LabHost(exe, out, "arc-length-demo-25a-results", compute="cpu", solve_timeout=7200, request_timeout=7200) as host:
        host.open_session("Phase 25A: read the definitions", timeout=86400)
        ladder_of = {r["name"]: r["evidence"][0] for r in host.data("requirement.list", limit=64)["items"]}
        variants = {v["name"]: v["id"] for v in host.data("variant.list", limit=32)["items"]}
        proposal = next((vid for name, vid in variants.items() if name.startswith("Proposal: Thinnest wall of the Box with a buckling factor of at least 3 in the two tip")), None)   # the core cuts a variant name at 89 bytes
        jobs = [] if proposal_only else [(name, None) for name in (LATERAL, VERTICAL, AXIAL_GUIDED, COLLAPSE_LATERAL, COLLAPSE_VERTICAL)]
        for vid in ((proposal,) if proposal_only else (proposal, variants.get("Box 1.6 mm walls"))):
            if vid:
                jobs += [(LATERAL, vid), (COLLAPSE_LATERAL, vid)]
        for name, vid in jobs:
            if only and name not in only:
                continue
            host.open_session(f"Phase 25A: {name}" + (f" on variant {vid}" if vid else ""), timeout=86400)
            host.call("draft.create")
            arguments = dict(id=ladder_of[name], **({"variant": vid} if vid else {}))
            result = host.data("verification.study.run", **arguments)
            kept = host.call("draft.commit")
            print(f"{name}{' (variant ' + vid + ')' if vid else ''}: ladder {ladder_of[name]} kept {kept.get('data', {}).get('results_kept')}", flush=True)
        host.call("project.save")


def solve(exe, out, made, store):
    results = {}
    with LabHost(exe, out, "arc-length-demo-solve", compute="cpu", solve_timeout=900) as host:
        for batch in range(0, len(made), 7):   # a session admits 8 experiments
            host.open_session("Solve the arc-length demo studies")
            host.call("draft.create")
            for title, sid in made[batch:batch + 7]:
                r = host.data("structural.solve", id=sid, compute="cpu")
                row = {"id": r["id"], "complete": r["complete"], "termination": r["termination"]}
                if r.get("nonlinear") and r["nonlinear"].get("arc_length"):
                    a = r["nonlinear"]["arc_length"]
                    row["critical_points"] = [(c["type"], round(c["load_factor"], 6)) for c in a["critical_points"]]
                    row["branches"] = [b["status"] for b in a["branches"]]
                elif r.get("buckling"):
                    row["buckling_factors"] = [round(x, 6) for x in host.data("structural.mode.list", id=r["id"])["buckling_factors"][:3]]
                results[title] = row
                if store:
                    Path(store).mkdir(parents=True, exist_ok=True)
                    stored = host.data("structural.result.store", id=r["id"])
                    row["stored"] = stored["path"]
                print(f"{title}: {row}", flush=True)
            host.call("draft.discard")
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", default=str(ROOT / "build/release/labctl"))
    parser.add_argument("--out", default=None, help="the project to write or to extend (default: examples/nonlinear-arc-length-demo.lab; with --phase25a, --keep-proposal or a Phase 25A task in --only: examples/nonlinear-arc-length-demo-25a.lab)")
    parser.add_argument("--solve", action="store_true", help="solve every study after building and print the outcome")
    parser.add_argument("--store", help="directory that receives the stored results (implies --solve)")
    parser.add_argument("--no-task", action="store_true", help="do not run the tasks (the project then holds them as drafts; the runs take about three hours)")
    parser.add_argument("--phase25a", action="store_true", help="Phase 25A: add the guided axial case, the collapse studies and requirements and the task of the guided case to the project at --out, keep the results of their mesh studies")
    parser.add_argument("--keep-proposal", action="store_true", help="run the mesh studies of the lateral buckling and collapse requirements on the proposal of the Phase 24C task (the wall that meets 'buckling at least 3') and keep their results")
    parser.add_argument("--only", help="with --resume: the keys of the tasks to run (comma separated; '' is the first task)")
    parser.add_argument("--resume", action="store_true", help="do not build: open the project at --out, create the tasks it lacks and run the ones that have not run yet")
    parser.add_argument("--examples", help="directory that receives real API responses of the task run (Phase 24C handoff)")
    parser.add_argument("--parallel", type=int, default=3, help="workers of the engine (the three load cases of a point run side by side)")
    args = parser.parse_args()
    if args.out is None:
        phase25a = args.phase25a or args.keep_proposal or any(key in PHASE25A_KEYS for key in (args.only or "").split(","))
        args.out = str(ROOT / ("examples/nonlinear-arc-length-demo-25a.lab" if phase25a else "examples/nonlinear-arc-length-demo.lab"))
    if args.keep_proposal:
        keep_phase25a_results(args.exe, args.out, proposal_only=True)
        return
    if args.phase25a:
        print(json.dumps(extend_phase25a(args.exe, args.out), indent=1))
        return
    if args.resume:
        for name, info in run_tasks(args.exe, args.out, args.examples, args.parallel, resume=True, only=args.only.split(",") if args.only else None).items():
            print(f"task {info['state']} ({name}): {info['run']['summary']}")
        return
    made = build(args.exe, args.out)
    print(f"built {args.out}: {len(made)} studies")
    if not args.no_task:
        for name, info in run_tasks(args.exe, args.out, args.examples, args.parallel).items():
            print(f"task {info['state']} ({name}): {info['run']['summary']}")
    if args.solve or args.store:
        solve(args.exe, args.out, made, args.store)


if __name__ == "__main__":
    main()
