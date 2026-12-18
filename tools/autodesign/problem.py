"""Design problem definition: parametric thin-walled cantilever boom families.

A *family* maps a small design vector (millimetres) onto named CAD parameters of a
Ergaster Part (profile in the YZ plane, extruded along X). Geometry, feasibility
rules and the engineering requirements live here; the numerics live in Ergaster.

Section axes: Y lateral (width), Z vertical (depth). The tip load acts in -Z.
"""
from dataclasses import dataclass, field

# ---- fixed engineering context (synthetic, handbook-typical constants) -----------------
BOOM_LENGTH_M = 0.25
TIP_LOAD_N = 1000.0
DENSITY = 2700.0            # kg/m^3  aluminium 6061-T6 (typical)
YOUNG = 69.0e9              # Pa
POISSON = 0.33
YIELD = 276.0e6             # Pa      yield strength; the allowable of EVERY stress gate is SIGMA_ALLOW = YIELD / SAFETY_FACTOR (global nominal stress and local linearized stress)
SAFETY_FACTOR = 1.5         # the only safety factor in the code: no factor 1.5 on bending, no primary / secondary split in the local gate

# Requirements the optimizer must satisfy (hard constraints)
F1_MIN_HZ = 400.0           # first natural frequency; avoids a 1x drive resonance
DELTA_MAX_M = 2.0e-3        # tip deflection allowed under TIP_LOAD_N (vertical)
RAYLEIGH_MEFF = 33.0 / 140.0   # effective tip mass fraction of a uniform cantilever
BUCKLING_FACTOR_MIN = 1.5  # eigenvalue factor, not nonlinear collapse safety
SIGMA_ALLOW = YIELD / SAFETY_FACTOR
# ---- load introduction and certified regions (explicit, physically stated) ---------------
# The tip resultant is introduced through the walls that carry the shear in the load
# direction (webs for the vertical load, flanges for the lateral load) as a uniform
# boundary traction. This is statically equivalent to the beam's end force and it does not
# push half the load through thin flanges as out-of-plane point loads. Whatever fitting really
# introduces the load is NOT certified: the zone within one section depth of the tip is excluded.
SUPPORT_BAND_FACTOR = 0.25   # support band: x in [0, 0.25 * max(W,H)] -> reported mean stress (not certified)
SUPPORT_ZONE_FACTOR = 1.0    # Saint-Venant length at the support: the converged reference region starts one depth away
LOAD_ZONE_FACTOR = 1.0       # load-introduction zone: x in [L - max(W,H), L] -> not certified
EPS_M = 1e-7                 # box slack in metres, below any mesh spacing


def section_extent_m(design):
    return max(design.get("W", design.get("bf")), design["H"]) * 1e-3


def wall_load_boxes(family_key, design, lateral):
    """One (center, half_extent, share) box per shear-carrying wall, in metres.

    Boxes select the end-section nodes/edges/facets of that wall for beam, shell and solid.
    CAD coordinates: box/I are centred on the origin; the channel web lies on y in [0, tw].
    """
    h, tw, tf = design["H"] * 1e-3, design["tw"] * 1e-3, design["tf"] * 1e-3
    width = design.get("W", design.get("bf")) * 1e-3
    x = BOOM_LENGTH_M
    if lateral:   # flanges carry lateral shear (in their own plane)
        cy = 0.0 if family_key != "channel" else width / 2
        return [((x, cy, sign * (h - tf) / 2), (1e-6, width / 2 + EPS_M, tf / 2 + EPS_M), 0.5) for sign in (-1, 1)]
    if family_key == "box":
        return [((x, sign * (width - tw) / 2, 0.0), (1e-6, tw / 2 + EPS_M, h / 2 + EPS_M), 0.5) for sign in (-1, 1)]
    cy = 0.0 if family_key == "ibeam" else tw / 2
    return [((x, cy, 0.0), (1e-6, tw / 2 + EPS_M, h / 2 + EPS_M), 1.0)]


def buckling_ladder(design, family_key="box"):
    """(initial size m, levels) for tracked local-buckling studies.

    A local wall mode needs about twenty shell elements across the narrowest plate to be resolved; the finest
    level is that size rounded to 5, 2.5 or 1.25 mm, and three coarser-to-finer levels end on it. The first
    level is usually too coarse to represent the mode: the mode tracker trims it instead of averaging it in."""
    if not all(key in design for key in ("H", "tw", "tf")) or ("W" not in design and "bf" not in design):
        return 2.5e-3 * 8, 4, 2.5
    width = design.get("W", design.get("bf"))
    plate = min(width - design["tw"], design["H"] - 2 * design["tf"])
    finest = 5.0 if plate / 20 >= 3.5 else 2.5 if plate / 20 >= 1.8 else 1.25
    return finest * 8e-3, 4, finest


def load_specs(family_key, design, lateral):
    """Keyword arguments of structural.load.set for each shear-carrying wall (type 6: resultant, uniform)."""
    out = []
    for (px, py, pz), (hx, hy, hz), share in wall_load_boxes(family_key, design, lateral):
        spec = dict(selector=4, type=6, tolerance=1e-6, px=px, py=py, pz=pz, hx=hx, hy=hy, hz=hz)
        spec["y" if lateral else "z"] = -TIP_LOAD_N * share
        out.append(spec)
    return out


def certified_regions(design):
    """Explicit boxes (lo, hi) in metres for the section displacement and the stress regions."""
    d = section_extent_m(design)
    big = 1.0
    band = SUPPORT_BAND_FACTOR * d
    return {
        "section": ([BOOM_LENGTH_M - 1e-6, -big, -big], [BOOM_LENGTH_M + 1e-6, big, big]),
        "free_field": ([SUPPORT_ZONE_FACTOR * d, -big, -big], [BOOM_LENGTH_M - LOAD_ZONE_FACTOR * d, big, big]),
        "support_band": ([-1e-9, -big, -big], [band, big, big]),
        "load_zone": ([BOOM_LENGTH_M - LOAD_ZONE_FACTOR * d, -big, -big], [BOOM_LENGTH_M + 1e-6, big, big]),
    }


def region_boxes(family_key, design):
    """Semantic shell regions as explicit boxes (m) over the free-field span: (lo, hi) per name.

    Element centroids select the regions. I and channel: the web wall (a single y on the web midline), the top and bottom flange walls (a single z on the
    flange midline); box: the two webs and the two flanges. The partition is exact: every element of the free field belongs to exactly one region."""
    h, tw, tf = design["H"] * 1e-3, design["tw"] * 1e-3, design["tf"] * 1e-3
    width = design.get("W", design.get("bf")) * 1e-3
    free_lo, free_hi = certified_regions(design)["free_field"]
    big, eps = 1.0, 1e-6
    zf = (h - tf) / 2
    def box(y0, y1, z0, z1):
        return ([free_lo[0], y0, z0], [free_hi[0], y1, z1])
    out = {"flange_top": box(-big, big, zf - eps, big), "flange_bottom": box(-big, big, -big, -zf + eps)}
    if family_key == "box":
        yw = (width - tw) / 2
        out["web_a"] = box(yw - eps, yw + eps, -zf + eps, zf - eps)
        out["web_b"] = box(-yw - eps, -yw + eps, -zf + eps, zf - eps)
    else:
        yw = 0.0 if family_key == "ibeam" else tw / 2
        out["web"] = box(yw - eps, yw + eps, -zf + eps, zf - eps)
    return out


# Slenderness proxies are guidance, not physical feasibility or buckling gates.
def wall_slenderness(design, family):
    width = design.get("W", design.get("bf"))
    web = (design["H"] - 2*design["tf"]) / design["tw"]
    flange = (width - (2 if family == "box" else 1)*design["tw"]) / design["tf"]
    if family == "ibeam": flange /= 2
    return {"web_clear_height_over_thickness": web, "flange_width_over_thickness": flange,
            "certification": "explicit shell buckling refinement required"}


@dataclass(frozen=True)
class Var:
    name: str          # CAD parameter name
    lo: float          # millimetres
    hi: float
    doc: str = ""


@dataclass
class Family:
    key: str
    title: str
    vars: list
    script: callable                      # () -> list[str] console lines creating the part (part id 1)
    geometry_checks: callable             # (dict name->mm) -> list[(label, margin)] ; margin >= 0 feasible
    section: callable                     # (dict name->mm) -> list of polygons [(outer, [holes])] in mm (y,z)
    notes: str = ""

    def bounds(self):
        return [(v.lo, v.hi) for v in self.vars]

    def names(self):
        return [v.name for v in self.vars]

    def as_dict(self, x):
        return {v.name: float(xi) for v, xi in zip(self.vars, x)}


# ---- helpers --------------------------------------------------------------------------
def _header(extra_params):
    lines = ["begin", 'part.create "Boom"',
             f'param.set 1 L length "{BOOM_LENGTH_M * 1000:g} mm"']
    for name, value in extra_params:
        lines.append(f'param.set 1 {name} length "{value} mm"')
    return lines


def _polygon(lines, sketch_id, first_point_id, points):
    """Sketch points followed by one polygon over them. Returns next free ID."""
    ids = []
    for y, z in points:
        lines.append(f'sketch.point {sketch_id} "{y}" "{z}"')
        ids.append(first_point_id)
        first_point_id += 1
    lines.append("sketch.polygon " + str(sketch_id) + " " + " ".join(map(str, ids)))
    return first_point_id + 1


# ---- Box (closed, doubly symmetric) ---------------------------------------------------
def _box_script():
    defaults = [("W", 40), ("H", 30), ("tw", 3), ("tf", 3)]
    lines = _header(defaults)
    sketch = 2 + 1 + len(defaults)       # part=1, L, 4 params -> sketch feature id
    lines += [f'sketch.create 1 YZ "Box section"',
              f'sketch.rect {sketch} "-W/2" "-H/2" "W" "H"',
              f'sketch.rect {sketch} "-W/2+tw" "-H/2+tf" "W-2*tw" "H-2*tf"',
              f'feature.extrude {sketch} L "Boom"']
    return lines


def _box_checks(d):
    w, h, tw, tf = d["W"], d["H"], d["tw"], d["tf"]
    return [("cavity_y", ((w - 2 * tw) - 4.0) / 4.0), ("cavity_z", ((h - 2 * tf) - 4.0) / 4.0)]


def _box_section(d):
    w, h, tw, tf = d["W"], d["H"], d["tw"], d["tf"]
    outer = [(-w / 2, -h / 2), (w / 2, -h / 2), (w / 2, h / 2), (-w / 2, h / 2)]
    inner = [(-w / 2 + tw, -h / 2 + tf), (w / 2 - tw, -h / 2 + tf),
             (w / 2 - tw, h / 2 - tf), (-w / 2 + tw, h / 2 - tf)]
    return [(outer, [inner])]


BOX = Family(
    "box", "Closed box tube",
    [Var("W", 20, 60, "outer width (lateral)"), Var("H", 20, 60, "outer depth (vertical)"),
     Var("tw", 1.2, 6, "side-wall thickness"), Var("tf", 1.2, 6, "top/bottom wall thickness")],
    _box_script, _box_checks, _box_section,
    notes="Closed section: high torsional stiffness, two internal plate fields.")


# ---- I-beam (open, doubly symmetric) --------------------------------------------------
def _i_points():
    return [("-bf/2", "-H/2"), ("bf/2", "-H/2"), ("bf/2", "-H/2+tf"), ("tw/2", "-H/2+tf"),
            ("tw/2", "H/2-tf"), ("bf/2", "H/2-tf"), ("bf/2", "H/2"), ("-bf/2", "H/2"),
            ("-bf/2", "H/2-tf"), ("-tw/2", "H/2-tf"), ("-tw/2", "-H/2+tf"), ("-bf/2", "-H/2+tf")]


def _i_script():
    defaults = [("bf", 40), ("H", 40), ("tw", 3), ("tf", 3)]
    lines = _header(defaults)
    sketch = 2 + 1 + len(defaults)
    lines.append('sketch.create 1 YZ "I section"')
    _polygon(lines, sketch, sketch + 1, _i_points())
    lines.append(f'feature.extrude {sketch} L "Boom"')
    return lines


def _i_checks(d):
    bf, h, tw, tf = d["bf"], d["H"], d["tw"], d["tf"]
    return [("web_clear", ((h - 2 * tf) - 6.0) / 6.0), ("flange_over_web", (bf - tw - 4.0) / 4.0)]


def _i_section(d):
    bf, h, tw, tf = d["bf"], d["H"], d["tw"], d["tf"]
    return [([(-bf / 2, -h / 2), (bf / 2, -h / 2), (bf / 2, -h / 2 + tf), (tw / 2, -h / 2 + tf),
              (tw / 2, h / 2 - tf), (bf / 2, h / 2 - tf), (bf / 2, h / 2), (-bf / 2, h / 2),
              (-bf / 2, h / 2 - tf), (-tw / 2, h / 2 - tf), (-tw / 2, -h / 2 + tf),
              (-bf / 2, -h / 2 + tf)], [])]


IBEAM = Family(
    "ibeam", "I-beam",
    [Var("bf", 15, 60, "flange width"), Var("H", 20, 70, "overall depth"),
     Var("tw", 1.2, 6, "web thickness"), Var("tf", 1.2, 6, "flange thickness")],
    _i_script, _i_checks, _i_section,
    notes="Open doubly symmetric section: best in-plane bending per mass, weak laterally/torsionally.")


# ---- C-channel (open, monosymmetric: shear centre offset -> bending/torsion coupling) ------
def _c_points():
    return [("0", "-H/2"), ("bf", "-H/2"), ("bf", "-H/2+tf"), ("tw", "-H/2+tf"),
            ("tw", "H/2-tf"), ("bf", "H/2-tf"), ("bf", "H/2"), ("0", "H/2")]


def _c_script():
    defaults = [("bf", 30), ("H", 40), ("tw", 3), ("tf", 3)]
    lines = _header(defaults)
    sketch = 2 + 1 + len(defaults)
    lines.append('sketch.create 1 YZ "C section"')
    _polygon(lines, sketch, sketch + 1, _c_points())
    lines.append(f'feature.extrude {sketch} L "Boom"')
    return lines


def _c_checks(d):
    bf, h, tw, tf = d["bf"], d["H"], d["tw"], d["tf"]
    return [("web_clear", ((h - 2 * tf) - 6.0) / 6.0), ("flange_over_web", (bf - tw - 4.0) / 4.0)]


def _c_section(d):
    bf, h, tw, tf = d["bf"], d["H"], d["tw"], d["tf"]
    return [([(0, -h / 2), (bf, -h / 2), (bf, -h / 2 + tf), (tw, -h / 2 + tf),
              (tw, h / 2 - tf), (bf, h / 2 - tf), (bf, h / 2), (0, h / 2)], [])]


CHANNEL = Family(
    "channel", "C-channel",
    [Var("bf", 15, 60, "flange width"), Var("H", 20, 70, "overall depth"),
     Var("tw", 1.2, 6, "web thickness"), Var("tf", 1.2, 6, "flange thickness")],
    _c_script, _c_checks, _c_section,
    notes="Open monosymmetric section: end-face load misses the shear centre, so it twists.")

FAMILIES = {f.key: f for f in (BOX, IBEAM, CHANNEL)}


def fmt_mm(value):
    """Deterministic CAD expression text for a millimetre value (ties cache keys to it)."""
    return f"{value:.6g} mm"


def expression_value_m(value_mm):
    """The value in metres that the CAD parameter holds after ``parameter.set`` with ``fmt_mm(value_mm)``: the design rounded to six significant digits."""
    return float(fmt_mm(value_mm).split()[0]) * 1e-3
