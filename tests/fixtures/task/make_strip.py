#!/usr/bin/env python3
"""Builds tests/fixtures/task/strip.lab/manifest: the project the task tests run on (Phase 24C).

    python3 tests/fixtures/task/make_strip.py [--exe build/release/labctl]

A steel strip (1 m x b x t, clamped at one end, a dead axial end force equal to the Euler load of the 20 mm x 2 mm section) idealized as a BEAM, one linear buckling study, so that the buckling
factor is lambda = (b t^3) / (20 mm * (2 mm)^3) to the accuracy of the beam elements (an exact t^3 law: the known optimum of the hard gate B3a). A solve takes a millisecond and a four level
refinement study 0.15 s, which is what lets the tests run the real engine through hundreds of evaluations. Records:
  parameters  L b t (the Part "Strip")
  studies     "Strip buckling" (structural type 3, beam), "Strip static" (type 0, no ladder: its requirement can never be judged)
  verification  "ladder4" (4 levels, metric 6)
  requirements  1 buckling factor >= 2 (ladder4), 2 mass <= 1 kg, 3 buckling factor >= the factor the FEM gives at t = 2.5 mm to the last digit (ladder4: at t = 2.5 mm the evidence band
                straddles the limit, so that point is UNDETERMINED and its neighbours are not), 4 buckling factor >= 2 with no verification study (one solve: refused at run),
                5 buckling factor >= 100 (ladder4: nothing in the range reaches it)
"""
import argparse, math, shutil, subprocess, sys, tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
from labclient import LabHost  # noqa: E402

GEOMETRY = """begin
part.create "Strip"
param.set 1 L length "1000 mm"
param.set 1 b length "20 mm"
param.set 1 t length "2 mm"
sketch.create 1 YZ "Strip section"
sketch.rect 5 "-b/2" "-t/2" "b" "t"
feature.extrude 5 L "Strip"
commit
save "{path}"
"""

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", default=str(ROOT / "build/release/labctl"))
    parser.add_argument("--out", default=str(ROOT / "tests/fixtures/task/strip.lab"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp) / "strip.lab"
        script = Path(temp) / "g.labscript"
        script.write_text(GEOMETRY.format(path=work))
        subprocess.run([args.exe, "--script", str(script)], check=True, stdout=subprocess.DEVNULL)
        with LabHost(args.exe, work, "strip-fixture", compute="cpu") as host:
            host.open_session("Build the task test fixture")
            host.call("draft.create")
            part = host.data("part.list")["items"][0]["id"]
            ids = {p["name"]: p["id"] for p in host.data("parameter.list", limit=64)["items"]}
            steel = host.call("material.set", name="Steel (generic, synthetic)", density=7850)["result_id"]
            steel_s = host.call("structural.material.set", material=steel, version=1, young=200e9, poisson=.3, expansion=12e-6, reference_temperature=293.15, provenance="Generic handbook values; test fixture")["result_id"]
            section = host.call("structural.section.set", family=0, name="Strip section", width=.02, height=.002, web=0, flange=0, width_parameter=ids["b"], height_parameter=ids["t"])["result_id"]
            euler = math.pi ** 2 * 200e9 * (.02 * .002 ** 3 / 12) / (4 * 1.0 ** 2)

            def study(name, kind):
                sid = host.call("structural.study.set", version=1, type=kind, iterations=40000, modes=1, refinement=0, size=.25, minimum_size=1e-7, tolerance=1e-8, name=name, element_order=2, preconditioner=4, idealization=1)["result_id"]
                region = host.call("structural.region.set", study=sid, part=part, material=steel_s, temperature=293.15)["result_id"]
                host.call("structural.idealization.set", region=region, section=section, length=1.0, length_parameter=ids["L"], ax=1, yy=1, ox=0, oy=0, oz=0)
                host.call("structural.bc.set", study=sid, region=region, selector=1, axis=0, coordinate=0.0, tolerance=1e-6, mask=63)
                host.call("structural.load.set", study=sid, region=region, selector=1, axis=0, coordinate=1.0, tolerance=1e-6, type=6, x=-euler, y=0, z=0)
                return sid
            buckling = study("Strip buckling", 3)
            ladder4 = host.call("verification.study.set", version=1, target=buckling, source="0", domain=0, kind=0, levels=4, metric=6, initial=.25, ratio=2.0, duration=1, absolute_tolerance=1e-9, relative_tolerance=.03, name="Strip ladder, 4 levels")["result_id"]
            host.call("parameter.set", id=ids["t"], expression="2.5 mm")
            host.data("verification.study.run", id=ladder4, compute="cpu")
            probe = host.call("requirement.set", version=1, name="probe", target=part, quantity=2, qualifier=0, sense=1, limit_source=0, limit=2.0, unit="", count=1, study=[buckling], evidence=[ladder4])["result_id"]
            straddle = host.data("requirement.evaluate", id=probe)["items"][0]["cases"][0]["value"]["value"]
            host.call("requirement.delete", id=probe)
            host.call("parameter.set", id=ids["t"], expression="2 mm")

            def requirement(name, **fields):
                return host.call("requirement.set", version=1, name=name, target=part, **fields)["result_id"]
            requirement("Buckling factor at least 2", quantity=2, qualifier=0, sense=1, limit_source=0, limit=2.0, unit="", count=1, study=[buckling], evidence=[ladder4])
            requirement("Mass at most 1 kg", quantity=5, qualifier=0, sense=0, limit_source=0, limit=1.0, unit="kg", count=0)
            requirement("Buckling factor at least the value at 2.5 mm", quantity=2, qualifier=0, sense=1, limit_source=0, limit=straddle, unit="", count=1, study=[buckling], evidence=[ladder4])
            requirement("Buckling factor at least 2, one solve", quantity=2, qualifier=0, sense=1, limit_source=0, limit=2.0, unit="", count=1, study=[buckling], evidence=["0"])
            requirement("Buckling factor at least 100", quantity=2, qualifier=0, sense=1, limit_source=0, limit=100.0, unit="", count=1, study=[buckling], evidence=[ladder4])
            host.call("draft.commit")
            host.call("project.save")
        out = Path(args.out)
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir(parents=True)
        shutil.copy(work / "manifest", out / "manifest")
    print(f"wrote {out}/manifest")

if __name__ == "__main__":
    main()
