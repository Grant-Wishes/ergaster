#!/usr/bin/env python3
"""Create one reproducible Phase 7 review project through the public labctl console.
Run while no app owns the destination. Never overwrites an existing project.
"""
from pathlib import Path
import shutil, subprocess, sys
root=Path(__file__).resolve().parents[1]
out=Path(sys.argv[1] if len(sys.argv)>1 else root/'.local/visual-review/Showcase.lab').resolve()
if out.exists():raise SystemExit('Destination exists; choose a fresh local review directory')
out.parent.mkdir(parents=True,exist_ok=True)
shutil.copytree(root/'tests/fixtures/portable/arm.lab',out)
commands='''entity.rename 9 "Arm — 300 mm"
part.create "Pivot collar"
param.set 47 radius length "25 mm"
sketch.create 47 XY "Collar profile"
sketch.circle 49 "0" "0" "radius"
feature.extrude 49 "12 mm" "Collar solid"
entity.move 47 0 0 0.274
part.create "Mount plate"
sketch.create 52 XY "Plate profile"
sketch.rect 53 "-70 mm" "-70 mm" "140 mm" "140 mm"
feature.extrude 53 "12 mm" "Plate solid"
entity.move 52 0 0 -0.012
'''+f'save "{out}"\n'
r=subprocess.run([str(root/'build/release/labctl'),'--load',str(out)],input=commands,text=True,capture_output=True,cwd=root)
print(r.stdout)
if r.returncode:raise SystemExit(r.stderr or 'Review command failed')
print(out)
