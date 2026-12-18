"""Evaluate one boom design through the Engineering API at a chosen numerical fidelity.

One evaluation = parameter edits in the session draft + two linear static solves
(vertical and lateral tip load) and, on request, the true modal solve. The in-loop
natural-frequency estimate is Rayleigh's quotient built from the *FEM* tip stiffness;
the lab's modal solver is used to calibrate it and to verify finalists.
"""
import math
import time
from dataclasses import dataclass, replace

from labclient import LabError, MAX_EXPERIMENTS_PER_SESSION, MAX_CALLS_PER_SESSION
import policy as POL
import problem as P


class HostExhausted(Exception):
    """The host used up its session allowance; the caller must restart the process."""


@dataclass(frozen=True)
class Fidelity:
    key: str
    order: int          # 1 = T4 (linear), 2 = T10 (quadratic)
    size_m: float
    preconditioner: int
    note: str = ""
    idealization: int = 0  # 0 solid, 1 beam, 2 shell


LEVELS = {
    "T4": Fidelity("T4", 1, 0.012, 1, "linear tetrahedra, 'fast' mesh (shear-locking trap)"),
    "F1": Fidelity("F1", 2, 0.025, 4, "Timoshenko beam global search; no local buckling certification", 1),
    "F2": Fidelity("F2", 2, 0.010, 4, "MITC4 shell working mesh", 2),
    "F3": Fidelity("F3", 2, 0.005, 4, "MITC4 shell refined mesh", 2),
    "F4": Fidelity("F4", 2, 0.015, 4, "T10 selected final verification"),
    "REF": Fidelity("REF", 2, 0.0025, 4, "calibration reference: the finest static shell level of the certification ladder", 2),
}


def rayleigh_frequency(tip_stiffness, mass_kg):
    return math.sqrt(tip_stiffness / (P.RAYLEIGH_MEFF * mass_kg)) / (2 * math.pi)


DEFAULT_LIMITS = {"delta_max": P.DELTA_MAX_M, "f_min": P.F1_MIN_HZ, "sigma_allow": P.SIGMA_ALLOW}


def classify(metrics, family, calibration=1.0, limits=None):
    """Constraint margins (>= 0 feasible, dimensionless) from raw metrics."""
    lim = limits or DEFAULT_LIMITS
    g = {}
    g["stress"] = (lim["sigma_allow"] - max(metrics["nominal_stress_z_Pa"], metrics["nominal_stress_y_Pa"])) / lim["sigma_allow"]
    g["frequency"] = calibration * metrics["f1_rayleigh_Hz"] / lim["f_min"] - 1.0
    g["deflection"] = (lim["delta_max"] - metrics["disp_z_m"]) / lim["delta_max"]
    return g


class Evaluator:
    """Stateful per-host evaluator: knows the ID map and what the draft currently holds."""

    def __init__(self, host, idmap, session_timeout=3600):
        self.host, self.ids = host, idmap
        self.session_timeout = session_timeout     # a local zone runs for hours: its sessions are opened with the timeout of the policy
        self.study_state = {}
        self.applied = {}
        self.load_state = {}
        self._fresh_session()

    # ---- session / draft lifecycle ------------------------------------------------
    def _fresh_session(self):
        host = self.host
        if host.sessions_left <= 0:
            raise HostExhausted()
        host.open_session("Autonomous design evaluation (no model edit is published)", timeout=self.session_timeout)
        host.call("draft.create")
        self.study_state, self.applied, self.load_state = {}, {}, {}

    def _ensure_budget(self, experiments):
        h = self.host
        if (h.session_experiments + experiments > MAX_EXPERIMENTS_PER_SESSION
                or h.session_calls + 64 > MAX_CALLS_PER_SESSION):
            self._fresh_session()

    # ---- primitives ---------------------------------------------------------------
    def _set_parameters(self, design):
        self.current_design = dict(design)
        for name, value in design.items():
            expr = P.fmt_mm(value)
            if self.applied.get(name) != expr:
                self.host.call("parameter.set", id=self.ids["parameters"][name], expression=expr)
                self.applied[name] = expr
        self._apply_loads(design)
        if self.ids["family"] == "channel" and "bf" in design:
            for key, value in self.ids.items():
                if key.endswith("_idealization"):
                    self.host.call("structural.idealization.set", id=value, oy=float(design["bf"]) / 2000)

    def _apply_loads(self, design):
        """Move each study's wall-resultant boxes with the design (the loads follow the walls)."""
        for key, lateral in (("static", False), ("lateral", True), ("buckling", False), ("buckling_lateral", True)):
            loads = self.ids.get(f"{key}_loads", [])
            for load_id, spec in zip(loads, P.load_specs(self.ids["family"], design, lateral)):
                state = tuple(sorted(spec.items()))
                if self.load_state.get(load_id) != state:
                    self.host.call("structural.load.set", id=load_id, **spec)
                    self.load_state[load_id] = state

    def _regions(self, result, design, lateral):
        """Section displacement and RAW stress statistics over explicit regions (never the hidden maximum)."""
        reg = P.certified_regions(design)
        axis = 1 if lateral else 2
        section = self.host.data("structural.result.region", id=result["id"], lo=reg["section"][0],
                                 hi=reg["section"][1], axis=axis, statistic=0)
        # Nominal support stress: the converged reference region [D, L-D] is fitted and extrapolated to the support
        # (hot-spot-stress practice). The singular value at the clamp is never read.
        free = self.host.data("structural.result.region", id=result["id"], lo=reg["free_field"][0],
                              hi=reg["free_field"][1], axis=0, statistic=3)
        if "value_Pa" not in free:
            raise LabError("nominal support stress region contains no element", "REFERENCE_MISSING")
        band = self.host.data("structural.result.region", id=result["id"], lo=reg["support_band"][0],
                              hi=reg["support_band"][1], axis=0, statistic=1)
        return {
            "section_displacement_m": abs(section["displacement"]["mass_weighted_mean_m"]),
            "nominal_support_Pa": free["value_Pa"], "free_field_elements": free["region"]["elements"],
            "free_field_fit_rms": free.get("nominal_support", {}).get("fit_relative_rms"),
            # A coarse beam has no element centroid inside the support band: its section fibre
            # stress at the support (the beam's raw maximum, not singular) stands in for the band mean.
            "support_band_mean_Pa": band.get("value_Pa", free["global_raw_peak"]["Pa"]),
            "raw_peak_Pa": free["global_raw_peak"]["Pa"], "raw_peak_origin": free["global_raw_peak"]["origin"],
            "raw_peak_position_m": free["global_raw_peak"]["position_m"],
        }

    def _configure(self, study, level, modes=None):
        want = (level.idealization, level.order, level.size_m, level.preconditioner, modes)
        if self.study_state.get(study) != want:
            kw = dict(id=study, size=level.size_m, element_order=level.order,
                      preconditioner=level.preconditioner, idealization=level.idealization)
            if modes is not None:
                kw["modes"] = modes
            key = next(key[:-6] for key, value in self.ids.items() if key.endswith("_study") and value == study)
            # Lower the mask before switching to a solid; raise it only after the
            # representation is explicit. Every edit still uses Command Core.
            self.host.call("structural.bc.set", id=self.ids[key + "_clamp"], mask=7)
            self.host.call("structural.study.set", **kw)
            if level.idealization:
                self.host.call("structural.bc.set", id=self.ids[key + "_clamp"], mask=63)
            self.study_state[study] = want

    def _solve(self, study, level, modes=None, timeout=None):
        """Numerical retries belong to Ergaster's structural strategy."""
        self._configure(study, level, modes)
        light = level.idealization == 1
        if level.order == 1 and self.host.compute == "auto":
            mesh = self.host.data("structural.mesh.inspect", id=study)
            light = mesh["nodes"] * 3 < 50000
        return self.host.solve(study, timeout=timeout, light=light)

    # ---- public -------------------------------------------------------------------
    def level_for(self, design, level_key):
        """The fidelity level of this design: F2 follows the family policy (open sections use an element size tied to the section)."""
        level = LEVELS[level_key]
        if level_key == "F2":
            return replace(level, size_m=POL.f2_size_m(POL.policy_for(self.ids["family"]), design))
        return level

    def buckling_screen(self, level_key="F3"):
        """Lowest buckling factor of each load pattern at a shell level, one solve each (no tracking): an ORDERING key for the candidates of a verification round and a flag
        near the requirement, never a gate and never a rejection (a coarse level can follow another mode, Phase 19). A failed solve is recorded, not raised."""
        try:
            got = self.buckling(level_key)
        except LabError as err:
            if err.code in ("HOST_DEAD", "TIMEOUT"):
                raise                           # the host is gone or out of time: the evaluation is a failure, not a missing screen
            return {"factor": None, "error": str(err)[:160], "level": level_key}
        except ValueError as err:
            return {"factor": None, "error": str(err)[:160], "level": level_key}
        cases = {name: case["factor"] for name, case in zip(("vertical", "lateral"), got["cases"])}
        return {"factor": got["factor"], "cases": cases, "level": level_key, "seconds": got["seconds"],
                "scope": "single lowest factor per load pattern at the " + level_key + " mesh; an ordering key, never a gate"}

    def evaluate(self, design, level_key, modal=False):
        """``modal``: False (static pair), True (+ the true modal solve) or "buckling" (+ modal + the single-solve buckling screen of both load patterns)."""
        level = self.level_for(design, level_key)
        need = 2 + (1 if modal else 0) + (2 if modal == "buckling" else 0)
        self._ensure_budget(need)
        t0 = time.perf_counter()
        self._set_parameters(design)
        z = self._solve(self.ids["static_study"], level)
        y = self._solve(self.ids["lateral_study"], level)
        mass = z["mass_kg"]
        rz, ry = self._regions(z, design, False), self._regions(y, design, True)
        # Section displacement is the certified response: the local maximum would include load-introduction bowing.
        kz = P.TIP_LOAD_N / rz["section_displacement_m"]
        ky = P.TIP_LOAD_N / ry["section_displacement_m"]
        fz, fy = rayleigh_frequency(kz, mass), rayleigh_frequency(ky, mass)
        metrics = {
            "backend_requested": self.host.compute,
            "backends": [z["compute"]["backend"], y["compute"]["backend"]],
            "solver_evidence": {"vertical": z.get("solver", {}), "lateral": y.get("solver", {})},
            "certification_eligible": level.order == 2 and level.idealization != 1,
            "idealization": level.idealization,
            "wall_slenderness": P.wall_slenderness(design, self.ids["family"]),
            "mesh_size_m": level.size_m,
            "timing_vertical": z.get("timing", {}), "timing_lateral": y.get("timing", {}),
            "model_warning": ("Beam: global response only; local wall buckling and channel warping require shell" if level.idealization == 1 else "Shell: local connections and through-thickness stress require solid verification" if level.idealization == 2 else "T4 cannot certify thin bending-dominated designs" if level.order == 1 else
                              "SOLID_MODEL_THIN_STRUCTURE: span/thickness exceeds 100; consider shell/beam modeling" if min(design.get("tw", 1e9), design.get("tf", 1e9)) < P.BOOM_LENGTH_M * 1000 / 100 else ""),
            "mass_kg": mass, "disp_z_m": rz["section_displacement_m"], "disp_y_m": ry["section_displacement_m"],
            "disp_max_z_m": z["maximum_displacement_m"], "disp_max_y_m": y["maximum_displacement_m"],
            # Governing screening stress: nominal support stress from the converged reference region, not the global raw peak.
            "nominal_stress_z_Pa": rz["nominal_support_Pa"],
            "nominal_stress_y_Pa": ry["nominal_support_Pa"],
            "stress_regions": {"vertical": rz, "lateral": ry},
            "result_ids": {"vertical": z["id"], "lateral": y["id"]},
            "raw_peak_vm_z_Pa": z["maximum_von_mises_Pa"], "raw_peak_vm_y_Pa": y["maximum_von_mises_Pa"],
            "f_rayleigh_z_Hz": fz, "f_rayleigh_y_Hz": fy, "f1_rayleigh_Hz": min(fz, fy),
            "nodes": z["nodes"], "dofs": z["dofs"], "elements": z["elements"],
            "iterations": z["iterations"] + y["iterations"], "min_quality": z["minimum_quality"],
            "mesh_hash": z["mesh_hash"], "residual": max(z["residual"], y["residual"]),
            "equilibrium": max(z["equilibrium"], y["equilibrium"]),
            "warnings": z["warnings"] | y["warnings"],
        }
        if modal:
            metrics.update(self.modal(level))
        if modal == "buckling":
            metrics["buckling_screen"] = self.buckling_screen(level_key)
        metrics["seconds"] = time.perf_counter() - t0
        return metrics

    def modal(self, level, modes=3):
        r = self._solve(self.ids["modal_study"], level, modes=modes)
        freqs = self.host.data("structural.mode.list", id=r["id"])["frequencies_Hz"]
        return {"modal_Hz": freqs, "f1_modal_Hz": freqs[0], "modal_residual": r["residual"],
                "modal_iterations": r["iterations"], "modal_result_id": r["id"]}

    def buckling(self, level_key="F3"):
        """Both service load patterns; no beam Euler surrogate for local buckling."""
        level = LEVELS[level_key]
        if level.idealization != 2:
            raise ValueError("local buckling certification requires a shell level")
        design = dict(self.current_design)
        self._ensure_budget(2)
        self._set_parameters(design)
        start = time.perf_counter()
        cases = []
        for key in ("buckling_study", "buckling_lateral_study"):
            result = self._solve(self.ids[key], level, modes=1)
            modes = self.host.data("structural.mode.list", id=result["id"])
            cases.append({"factor": modes["buckling_factors"][0], "residual": modes["eigen_residuals"][0],
                          "orthogonality": modes["orthogonality_residual"], "result": result})
        return {"factor": min(case["factor"] for case in cases), "cases": cases,
                "seconds": time.perf_counter() - start, "verified": False,
                "scope": "linear perfect-geometry buckling of the two separate reference load patterns"}
