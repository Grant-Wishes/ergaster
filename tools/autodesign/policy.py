"""Family-specific fidelity policy (Phase 20).

One small table answers, for every section family, which model screens, which model only advises, which gates are required and when
the solid is used. Nothing else in AutoDesign branches on the family name for fidelity decisions: the evaluator, the screening
module, the certification chain and the campaign read this table.

BOX     closed doubly symmetric section. The Timoshenko beam is a validated strong cheap predictor (Phase 19: 139.104 g candidate,
        beam within 1-2 % of the shell for displacement, frequency and nominal stress), so the beam screens and the shell certifies.
I, C    open sections. The beam omits warping torsion and shear-centre kinematics (docs/OPEN_SECTION_FIDELITY.md): its first mode is
        Saint-Venant torsion, the load of a channel web misses the shear centre. It is ADVISORY (mass, ranking, uncoupled bending): it never
        rejects and never promotes. The shell F2 screens, the shell ladders certify, the solid is used selectively.
"""
from dataclasses import dataclass

SCREEN, ADVISORY = "SCREEN", "ADVISORY"
REQUIRED, SELECTIVE = "REQUIRED", "SELECTIVE"

COMMON_GATES = ("geometry", "displacement_vertical", "stress_nominal_support_vertical", "stress_nominal_support_lateral",
                "modal", "buckling_vertical", "buckling_lateral")


@dataclass(frozen=True)
class FamilyPolicy:
    key: str
    beam_role: str               # SCREEN: the beam may screen; ADVISORY: ranking only, never a decision
    screening_level: str         # the model whose result decides promotion ("F1" beam or "F2" shell working mesh)
    f2_adaptive: bool            # F2 element size follows the section so that at least 6 elements span the bending-carrying walls
    t10: str                     # REQUIRED for certification, or SELECTIVE (final candidate / local 3D / model calibration)
    required_gates: tuple
    beam_limitations: tuple      # human- and agent-readable statement of what the beam omits for this family
    regions: tuple               # semantic shell regions reported for engineering interpretation

    def requires(self, gate):
        return gate in self.required_gates or (gate == "t10" and self.t10 == REQUIRED)


BOX = FamilyPolicy(
    "box", SCREEN, "F1", False, REQUIRED, COMMON_GATES + ("t10",),
    ("local plate buckling and junction stress are not in the beam", "the shell is the model of record; the beam only screens"),
    ("web_a", "web_b", "flange_top", "flange_bottom"))

IBEAM = FamilyPolicy(
    "ibeam", ADVISORY, "F2", True, SELECTIVE, COMMON_GATES,
    ("no warping torsion: the beam first mode is Saint-Venant torsion (the shell first mode is usually lateral bending)",
     "no restrained-warping stress at the clamp", "local flange/web plate behaviour is absent"),
    ("web", "flange_top", "flange_bottom"))

CHANNEL = FamilyPolicy(
    "channel", ADVISORY, "F2", True, SELECTIVE, COMMON_GATES,
    ("no shear-centre kinematics: a web load misses the shear centre and the section twists (Vlasov torque F*e)",
     "no bending-torsion coupling of the monosymmetric section; the beam first mode is torsion about the centroid axis",
     "no restrained-warping stress at the clamp", "local flange/web plate behaviour is absent"),
    ("web", "flange_top", "flange_bottom"))

POLICIES = {p.key: p for p in (BOX, IBEAM, CHANNEL)}


def policy_for(family_key):
    if family_key not in POLICIES:
        raise KeyError(f"no fidelity policy for section family {family_key!r}")
    return POLICIES[family_key]


def f2_size_m(policy, design, default=0.010, minimum=0.0025, bending_elements=6):
    """Shell F2 element size (m). Fixed 10 mm for the box; for open sections at least ``bending_elements`` elements span the
    narrower of the flange width and the depth (in-plane bending of the flange or the web), within [2.5, 10] mm.

    In-plane bending of a flat wall with the bilinear membrane over-stiffens by about 0.45/n^2 with n elements across it
    (docs/OPEN_SECTION_FIDELITY.md): n = 6 keeps that near 1 % where 10 mm gave 12 % on a 15 mm flange."""
    if not policy.f2_adaptive:
        return default
    width = design.get("W", design.get("bf"))
    span = min(width, design["H"]) * 1e-3
    return min(default, max(minimum, span / bending_elements))
