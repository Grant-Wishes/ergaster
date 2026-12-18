"""Minimal deterministic reproduction of the Phase 20 family-dominance defect against the campaign.py of the baseline commit (590bfee).

Setup: the box search is cached with an F1 (beam) screening archive whose lightest feasible design is 139 g -- UNVERIFIED, nothing was certified.
The I-beam search then reaches its F2 front at 225 g with a deflection of 0.89 mm (the box has 1.145 mm).  stage_search compares masses only and
against the unverified screening mass of another family: the I-beam is declared 'dominated' and its refinement is skipped.
"""
import json, subprocess, sys, tempfile, types, importlib.util
from pathlib import Path
src = subprocess.run(["git", "-C", "/data/lab", "show", "590bfee:tools/autodesign/campaign.py"], capture_output=True, text=True, check=True).stdout
sys.path.insert(0, "/data/lab/tools/autodesign")
mod = types.ModuleType("campaign_phase20"); mod.__file__ = "/data/lab/tools/autodesign/campaign_phase20.py"
exec(compile(src, mod.__file__, "exec"), mod.__dict__)
import moo, problem as P
tmp = Path(tempfile.mkdtemp())
c = object.__new__(mod.Campaign)
c.out, c.seed, c.state, c.farms, c.maps, c.bases = tmp, 1, {"calibration": {}, "corrections": {}}, {}, {}, {}
c.log = lambda *a: print("   log:", *a)
# box: cached search, F1 archive lightest feasible 139 g, never verified
c._save("search-box", {"family": "box", "rounds": [{"archive": [{"x": [40, 30, 3, 3], "f": [0.139, 1.145e-3], "cv": 0.0, "info": {"numerically_valid": True}}]}], "corrections": {}})
# ibeam: F2 front at 225 g, 0.89 mm
front = [moo.Ind([40, 40, 3, 3], [0.225, 0.89e-3], 0.0, {"numerically_valid": True})]
c.run_nsga = lambda *a, **k: (front, list(front), [])
c.thin = lambda inds, k: inds
result = c.stage_search("ibeam", pop=4, gens=1, rounds=1)
print("ibeam dominated by:", result.get("dominated"))
print("box leader is verified?  NO: no certification exists in this campaign (verify-box.json absent:", c._load("verify-box"), ")")
print("deflection ibeam 0.89 mm < box 1.145 mm -> not dominated in (mass, deflection)")
