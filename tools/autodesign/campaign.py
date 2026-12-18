"""Evidence-gated multi-fidelity design campaign driven entirely through the Engineering API.

Stages (each persisted, so a campaign can be interrupted and resumed; see store.py and docs/AUTODESIGN_CAMPAIGN_RECOVERY.md):
  ladder     fidelity ladder vs closed-form theory on a reference design (exposes the T4 trap)
  calibrate  true modal solves vs Rayleigh estimates -> frequency calibration factor
  search     constrained NSGA-II on the family's screening fidelity (policy.py: beam F1 for the box, shell F2 with its true modal frequency for I and
             channel), with multi-fidelity correction loop; every evaluated design enters the ARCHIVE with its evidence class (ranking.py)
  verify     promote finalists to refined mesh; the evidence chain of ``certification.certify`` (one source of truth) with the time budget of budget.py;
             selective T10 on the winner of the open families; families run concurrently, a family is left unverified only by a recorded COST_SKIP
  audit      the F2 bands are checked against the campaign's own evidence: promoted candidates that were certified, and a sample of the F2 REJECTIONS
             re-evaluated at the reference (screening.GuardBand)
  trap       the same search on linear tetrahedra, then re-evaluated honestly
  robust     tolerance Monte Carlo of every family winner (robust.py: what the sample can and cannot say), tightened limits, the lightest certified candidate
             that meets them or a tightened search and verification, confirmation
  commit     publish the winner through draft -> diff -> commit -> save, reopen it and check it against the audit; baseline project untouched
"""
import hashlib
import json
import math
import os
import random
import shutil
import statistics
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from dataclasses import asdict, dataclass, field
from pathlib import Path

import budget as B
import certification
import discrepancy
import moo
import policy as POL
import problem as P
import ranking as R
import robust as ROB
import screening as SC
import theory
from bootstrap import bootstrap
from evaluator import DEFAULT_LIMITS, LEVELS, classify, rayleigh_frequency
from farm import Farm
from labclient import LabHost, LabError, kill_all
from sched import SlotTracker, labctl_processes
from store import Journal, StudyCache, atomic_json, fingerprint_file, read_json

DEFAULTS = {"box": dict(W=40, H=30, tw=3, tf=3), "ibeam": dict(bf=40, H=40, tw=3, tf=3),
            "channel": dict(bf=30, H=40, tw=3, tf=3)}
Z_99 = 2.326                       # one-sided 99 % normal quantile
HV_REF = (0.6, 6.0e-3)             # mass kg, deflection m: hypervolume reference point


def quantile(values, q):
    v = sorted(values)
    if not v:
        return float("nan")
    k = (len(v) - 1) * q
    lo, hi = int(math.floor(k)), int(math.ceil(k))
    return v[lo] + (v[hi] - v[lo]) * (k - lo)


def tree_digest(path):
    """Digest of every file under a project directory (lock files excluded): proves a baseline project was not touched."""
    digest = hashlib.sha256()
    root = Path(path)
    for file in sorted(p for p in root.rglob("*") if p.is_file() and not p.name.endswith(".writer.lock")):
        digest.update(str(file.relative_to(root)).encode())
        digest.update(hashlib.sha256(file.read_bytes()).digest())
    return digest.hexdigest()[:16]


@dataclass
class Settings:
    """Everything that sizes a campaign. The defaults are the full campaign; ``bounded()`` is the Phase 21 integration profile (same stages, small numbers)."""
    pop: int = 32
    gens: int = 16
    rounds: int = 2
    refine_pop: int = 24
    refine_gens: int = 8
    promote: int = 18
    calibrate_samples: int = 8
    verify_k: dict = field(default_factory=lambda: {"box": 3, "ibeam": 3, "channel": 3})
    verify_rounds: int = 3
    family_floor: int = 1              # verification rounds every family gets before the cost skip may apply
    dominance: str = "certified"       # "certified": a family is skipped only when a GLOBAL_PASS candidate dominates its optimistic ideal point; "off": never
    cert_workers: int = 4
    budget_scale: float = 1.0
    robust_geometry: int = 40
    robust_scale: int = 100
    robust_k: int = 3
    robust_rounds: int = 2
    robust_target: float = 0.99
    buckling_order_margin: float = 1.25  # candidates whose F3 single-solve buckling factor is at least this multiple of the requirement are certified first (ordering only; coarse-level error -5..+15 %)
    completion_rounds: int = 1         # after the first verified candidate: rounds limited to the untested F3-feasible candidates LIGHTER than it (the first round stops at a winner)
    robust_search: str = "if_needed"   # "if_needed": the lightest certified candidate that meets the tightened limits; "always": also run the tightened search + verification
    trap_pop: int = 32
    trap_gens: int = 12
    audit_rejections: int = 12         # F2 rejections per open family re-evaluated at the reference
    audit_stress_refine: int = 0
    bands: str = str(SC.CALIBRATION)

    @classmethod
    def bounded(cls):
        return cls(pop=8, gens=3, rounds=1, refine_pop=8, refine_gens=2, promote=6, calibrate_samples=6, verify_k={"box": 2, "ibeam": 2, "channel": 2}, verify_rounds=1,
                   robust_geometry=40, robust_scale=100, robust_k=1, robust_rounds=1, completion_rounds=0, robust_search="always", trap_pop=8, trap_gens=2, audit_rejections=8)

    def to_dict(self):
        return asdict(self)


class Campaign:
    TOL_MM = {"sigma": 0.10, "clip": 0.25}
    SCALE_CV = {"E": 0.03, "rho": 0.01, "load": 0.05}
    bands = {}            # class defaults: a unit test may build a Campaign without a calibration, a guard or an archive
    guard = None
    archive = None
    settings = Settings()

    def __init__(self, out_dir, exe, workers=8, seed=20261015, log=print, compute="auto", gpu_concurrency=4, solve_timeout=180, settings=None, wall_budget_s=None, readonly=False):
        self.out = Path(out_dir)
        self.out.mkdir(parents=True, exist_ok=True)
        self.exe, self.workers, self.seed = exe, workers, seed
        self._log = log
        self.compute, self.solve_timeout = compute, solve_timeout
        self.settings = settings or Settings()
        self.gpu_slots = SlotTracker(gpu_concurrency)
        self.farms, self.maps, self.bases = {}, {}, {}
        self.t0 = time.time()
        self.t0_mono = time.monotonic()
        self.deadline = None if wall_budget_s is None else self.t0_mono + wall_budget_s
        self.lock = threading.RLock()
        self.interrupted = False
        self.state = self._load("state") or {"calibration": {}, "corrections": {}}
        self.code = fingerprint_file(exe)
        self.store = StudyCache(self.out / "studies", self.code)
        self.journal = Journal(self.out / "journal.jsonl")
        self.archive = R.Archive(self.out / "archive.json")
        self.budget = B.Budget(self.settings.budget_scale, "cpu" if compute == "cpu" else "cuda")
        self.bands = SC.load_calibration(self.settings.bands)
        self.guard = SC.GuardBand()
        saved = self._load("guard")
        if saved:
            self.guard.counts = {k: list(v) for k, v in saved.get("counts", self.guard.counts).items()}
            self.guard.events = saved.get("events", [])
        self.cert_pool = ThreadPoolExecutor(max_workers=self.settings.cert_workers, thread_name_prefix="certify")
        self.certs = {"reused": 0, "run": 0}
        self.readonly = readonly
        self.manifest = self._load("campaign") or {"version": 2, "seed": seed, "created": self.t0, "invocations": [], "stages": {}}
        reaped = 0
        if not readonly:
            reaped = self.claim_directory()
            self.manifest["settings"] = self.settings.to_dict()
            self.manifest["code_fingerprint"] = self.code
        self.invocation = {"pid": os.getpid(), "started": self.t0, "ended": None, "status": "running", "orphans_reaped": reaped}
        if not readonly:
            self.manifest["invocations"].append(self.invocation)
            self._save("campaign", self.manifest)
            self.event("campaign_start", seed=seed, resumed=len(self.manifest["invocations"]) > 1, orphans_reaped=reaped, code=self.code)

    # ---- plumbing -----------------------------------------------------------------
    def log(self, *a):
        line = f"[{time.time() - self.t0:7.1f}s] " + " ".join(str(x) for x in a)
        self._log(line)
        with (self.out / "campaign.log").open("a") as f:
            f.write(line + "\n")

    def event(self, name, **fields):
        self.journal.add(name, **fields)

    def _load(self, name):
        return read_json(self.out / f"{name}.json")

    def _save(self, name, data):
        atomic_json(self.out / f"{name}.json", data)

    def save_state(self):
        self._save("state", self.state)

    @staticmethod
    def alive(pid):
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return False
        except PermissionError:
            return True
        return True

    def claim_directory(self):
        """One campaign process per directory. An invocation recorded as running whose process is dead was killed (SIGKILL cannot clean up): it is marked, and the
        hosts it left behind (they belong to this directory and are stale) are killed. A live one means the directory is in use: refuse, never touch its hosts."""
        for inv in self.manifest["invocations"]:
            if inv.get("status") == "running":
                if inv["pid"] != os.getpid() and self.alive(inv["pid"]):
                    raise RuntimeError(f"campaign directory {self.out} is in use by process {inv['pid']}")
                inv["status"] = "killed"
        stale = labctl_processes(str(self.out))
        for pid in stale:
            try:
                os.kill(pid, 9)
            except OSError:
                pass
        return len(stale)

    @contextmanager
    def stage(self, name):
        """Marks a stage running / done / failed / interrupted in the manifest and the journal, with its wall time."""
        began = time.time()
        with self.lock:
            self.manifest["stages"][name] = {"status": "running", "started": began, "invocation": len(self.manifest["invocations"])}
            self._save("campaign", self.manifest)
        self.event("stage_start", stage=name)
        status = "done"
        try:
            yield
        except KeyboardInterrupt:
            status = "interrupted"
            raise
        except BaseException:
            status = "failed"
            raise
        finally:
            with self.lock:
                self.manifest["stages"][name].update(status=status, ended=time.time(), seconds=time.time() - began)
                self._save("campaign", self.manifest)
            self.event("stage_end", stage=name, status=status, seconds=time.time() - began)

    def remaining(self):
        return None if self.deadline is None else self.deadline - time.monotonic()

    def family_farm(self, key):
        with self.lock:
            if key not in self.farms:
                fam = P.FAMILIES[key]
                ids, base = bootstrap(self.exe, fam, self.out / "projects")
                self.maps[key], self.bases[key] = ids, base
                self.farms[key] = Farm(self.exe, fam, ids, base, self.out / "work",
                                       workers=self.workers, ledger=self.out / "ledger.jsonl", log=self.log, compute=self.compute, gpu_slots=self.gpu_slots, solve_timeout=self.solve_timeout)
            return self.farms[key]

    def cal(self, key):
        return self.state["calibration"].get(key, {}).get("c", 0.95)

    def close(self, status=None):
        if self.interrupted or status == "interrupted":
            kill_all()                               # an interrupted campaign must not wait for (or leave) running solves
        self.cert_pool.shutdown(wait=not (self.interrupted or status == "interrupted"), cancel_futures=True)
        if self.readonly:
            return
        total = self._load("run_stats") or {}
        for farm in self.farms.values():
            farm.close()
            for k, v in farm.stats.items():
                total[k] = total.get(k, 0) + v
        total["campaign_invocations"] = total.get("campaign_invocations", 0) + 1
        total["wall_clock_seconds"] = total.get("wall_clock_seconds", 0) + (time.time() - self.t0)
        self._save("run_stats", total)
        self.archive.save()
        self._save("guard", self.guard.to_dict())
        self._save("budget", self.budget.summary() | {"records": self.budget.records})
        self.invocation.update(ended=time.time(), status=status or ("interrupted" if self.interrupted else "completed"),
                               store=dict(self.store.stats), certifications=dict(self.certs), gpu=self.gpu_slots.report())
        self._save("campaign", self.manifest)
        self.event("campaign_end", status=self.invocation["status"])

    # ---- objective adapter --------------------------------------------------------
    @staticmethod
    def adapt(metrics, corr=None, x=None):
        """Apply multi-fidelity corrections (cheap -> refined mesh) to raw metrics, for ranking only.

        A correction is guidance: it is skipped when its calibration is unstable or the design lies outside the
        calibrated range (see discrepancy.py), and it is never read by certification."""
        m = dict(metrics)
        ok, why = discrepancy.applies(corr, x)
        m["correction_applied"], m["correction_note"] = bool(corr) and ok, why
        if corr and ok:
            m["disp_z_m"] *= corr.get("disp", 1.0)
            m["disp_y_m"] *= corr.get("disp", 1.0)
            m["nominal_stress_z_Pa"] *= corr.get("vm", 1.0)
            m["nominal_stress_y_Pa"] *= corr.get("vm", 1.0)
            kz, ky = P.TIP_LOAD_N / m["disp_z_m"], P.TIP_LOAD_N / m["disp_y_m"]
            m["f_rayleigh_z_Hz"] = rayleigh_frequency(kz, m["mass_kg"])
            m["f_rayleigh_y_Hz"] = rayleigh_frequency(ky, m["mass_kg"])
            m["f1_rayleigh_Hz"] = min(m["f_rayleigh_z_Hz"], m["f_rayleigh_y_Hz"])
        return m

    @staticmethod
    def cad_mass(fam, design):
        """Mass of the design from its sharp-corner section (the shell of an I section counts the junction overlap twice): the objective and the ranking mass."""
        return theory.reference(fam, design)["mass_kg"]

    def screening_bands(self, key):
        return (self.bands.get(key) or {}).get("bands")

    def screening_domain(self, key):
        return (self.bands.get(key) or {}).get("domain")

    def displacement_band(self, key):
        """(pessimism, optimism) of the screening deflection as fractions of the screening value: the true value lies in
        [screen * (1 - pessimism), screen * (1 + optimism)]. The beam of the box is a validated strong predictor; the shell F2 bands are the calibrated ones."""
        if key == "box":
            return R.BEAM_DISPLACEMENT_BAND, R.BEAM_DISPLACEMENT_BAND
        band = (self.screening_bands(key) or {}).get("disp_v") or {}
        pess, opt = band.get("pessimism"), band.get("optimism")
        return (0.05 if pess is None else pess), (0.05 if opt is None else opt)

    def screening_record(self, key, design, metrics, g, cv, level, tag):
        """Evidence class of a screened design. INFEASIBLE only when the violation is established: for the shell F2 the screening decision (REJECT after the
        calibrated pessimism, inside the supported range); for the beam of the box a margin below the validated beam band. A violation inside the band is SCREENED."""
        fam = P.FAMILIES[key]
        pess, opt = self.displacement_band(key)
        disp = abs(metrics["disp_z_m"])
        extra = {"tag": tag}
        reason, status = None, R.SCREENED
        if POL.policy_for(key).beam_role == POL.ADVISORY and "f1_modal_Hz" in metrics:
            decision = SC.screen(metrics, key, design, DEFAULT_LIMITS, self.screening_bands(key), domain=self.screening_domain(key), guard=self.guard)
            extra["screening"] = {"decision": decision["decision"], "flags": decision["flags"], "calibrated": decision["calibrated"]}
            if decision["decision"] == SC.REJECT:
                status, reason = R.INFEASIBLE, "F2_" + decision["reasons"][0]["quantity"].upper()
        elif any(v < -R.BEAM_DISPLACEMENT_BAND for v in g.values()):
            status, reason = R.INFEASIBLE, "BEAM_" + min(g, key=g.get).upper()
        if status == R.SCREENED and cv > 0:
            extra["violation_within_band"] = True
        low, high = disp * (1 - pess), disp * (1 + opt)
        if SC.OUT_OF_RANGE in (extra.get("screening") or {}).get("flags", ()):
            low, high = R.UNSUPPORTED_LOW, R.UNSUPPORTED_HIGH       # outside the calibrated range no band is supported: the interval is unbounded, it never dominates and is never dominated by a certified one
        return R.record(key, design, status, mass_kg=self.cad_mass(fam, design), disp_m=disp, disp_opt_m=low, disp_cons_m=high,
                        cv=cv if status == R.INFEASIBLE else 0.0, reason=reason, level=level, **extra)

    def register_population(self, fam, level, individuals, tag):
        """Every evaluated design enters the archive: the evidence class of the screening result, censored when there is no usable result."""
        for ind in individuals:
            design = fam.as_dict(ind.x)
            info = ind.info or {}
            mass = self.cad_mass(fam, design)
            if "metrics" not in info:
                outcome = info.get("outcome")
                if not info.get("numerically_valid", True):
                    status = outcome if outcome in R.CENSORED else "SOLVER_FAILED"
                    rec = R.record(fam.key, design, status, mass_kg=mass, disp_m=ind.f[1], level=level, reason=info.get("failure"), tag=tag)
                else:
                    rec = R.record(fam.key, design, R.INFEASIBLE, mass_kg=mass, disp_m=ind.f[1], cv=ind.cv, level=level, reason="GEOMETRY_RULE", tag=tag)
            else:
                rec = self.screening_record(fam.key, design, info["metrics"], info["g"], ind.cv, level, tag)
            self.archive.put(rec, f"screen:{tag}")

    def make_problem(self, fam, level, corr=None, cal=1.0, limits=None):
        """Return evaluate_batch(xs) -> [(objectives, cv, info)] for NSGA-II. Objectives: the CAD mass and the vertical deflection at the screening level."""
        farm = self.family_farm(fam.key)
        lim = limits or DEFAULT_LIMITS
        # An open section screened by the shell F2 uses the TRUE lowest mode: its first mode is torsion or a coupled mode, which a bending Rayleigh quotient overestimates.
        modal = level == "F2" and POL.policy_for(fam.key).beam_role == POL.ADVISORY
        cal = 1.0 if modal else cal
        bands, domain = self.screening_bands(fam.key), self.screening_domain(fam.key)

        def evaluate_batch(xs):
            designs = [fam.as_dict(x) for x in xs]
            geo = [fam.geometry_checks(d) for d in designs]
            ok_idx = [i for i, g in enumerate(geo) if all(m >= 0 for _, m in g)]
            records = farm.evaluate_many([designs[i] for i in ok_idx], level, modal=modal) if ok_idx else []
            by_index = dict(zip(ok_idx, records))
            out = []
            for i, d in enumerate(designs):
                violation = sum(max(0.0, -m) for _, m in geo[i])
                if i not in by_index or not by_index[i]["ok"]:
                    ref = theory.reference(fam, d)
                    kind = "geometry" if i not in by_index else by_index[i].get("error")
                    out.append(([ref["mass_kg"], ref["disp_z_timoshenko_m"]],
                                1.0 + violation if i not in by_index else 0.0,
                                {"failure": kind, "outcome": "MODEL_INVALID" if i not in by_index else by_index[i]["outcome"],
                                 "numerically_valid": i not in by_index}))
                    continue
                m = self.adapt(by_index[i]["metrics"], corr, xs[i])
                if modal:
                    m["f1_rayleigh_Hz"] = m["f1_modal_Hz"]
                    m["frequency_basis"] = "true lowest shell mode (F2 modal); Rayleigh bending estimate not used"
                g = classify(m, fam, cal, limits)
                if modal:
                    # the constraints of the certification chain: stress combined with the nominal shear, moved by the calibrated pessimism of F2 inside the supported range
                    cv = violation + SC.violation(m, fam.key, d, lim, bands, domain)
                else:
                    cv = violation + sum(max(0.0, -v) for v in g.values())
                out.append(([self.cad_mass(fam, d), m["disp_z_m"]], cv, {"metrics": m, "g": g, "outcome": "SCREEN_PASS" if cv == 0 else "SCREEN_FAIL", "numerically_valid": True}))
            return out
        return evaluate_batch

    # ---- stage: ladder ------------------------------------------------------------
    def stage_ladder(self, levels=("T4", "F1", "F2", "F3", "F4")):
        cached = self._load("ladder")
        if cached:
            return cached
        rows = {}
        for key, design in DEFAULTS.items():
            fam = P.FAMILIES[key]
            farm = self.family_farm(key)
            ref = theory.reference(fam, design)
            self.log(f"ladder {key}: theory EB dz={ref['disp_z_euler_m'] * 1e3:.4f} mm  Timoshenko={ref['disp_z_timoshenko_m'] * 1e3:.4f} mm")
            rows[key] = {"design": design, "theory": {k: v for k, v in ref.items() if k != "props"},
                         "section": ref["props"], "levels": {}}
            for level in levels:
                if level == "F4" and key != "box":
                    continue            # thin open sections: reference mesh is impractically slow on this host
                t = time.time()
                rec = farm.evaluate_many([design], level)[0]
                rows[key]["levels"][level] = rec["metrics"] if rec["ok"] else {"error": rec.get("error"), "message": rec.get("message")}
                if rec["ok"]:
                    m = rec["metrics"]
                    self.log(f"  {level}: dz={m['disp_z_m'] * 1e3:.4f} dy={m['disp_y_m'] * 1e3:.4f} mm  vm={max(m['nominal_stress_z_Pa'], m['nominal_stress_y_Pa']) / 1e6:.1f} MPa  dofs={m['dofs']}  {time.time() - t:.1f}s")
                else:
                    self.log(f"  {level}: FAILED {rec.get('error')} {rec.get('message')}")
        self._save("ladder", rows)
        return rows

    # ---- stage: calibrate ---------------------------------------------------------
    def stage_calibrate(self, samples=None):
        cached = self._load("calibration")
        if cached:
            self.state["calibration"] = cached["factors"]
            self.save_state()
            return cached
        samples = samples or self.settings.calibrate_samples
        rng = random.Random(self.seed)
        result = {"samples": {}, "factors": {}}
        for key, fam in P.FAMILIES.items():
            farm = self.family_farm(key)
            xs = moo.latin_hypercube(samples * 6, fam.bounds(), rng)
            designs = [fam.as_dict(x) for x in xs]
            designs = [d for d in designs if all(m >= 0 for _, m in fam.geometry_checks(d))][:samples]
            designs.insert(0, DEFAULTS[key])
            self.log(f"calibrate {key}: {len(designs)} designs with true modal solve (F2)")
            recs = farm.evaluate_many(designs, "F2", modal=True)
            rows, ratios = [], []
            for rec in recs:
                if not rec["ok"]:
                    self.log(f"  failed: {rec.get('error')} {rec.get('message')}")
                    continue
                m = rec["metrics"]
                ratio = m["f1_modal_Hz"] / m["f1_rayleigh_Hz"]
                ratios.append(ratio)
                rows.append({"design": rec["design"], "f1_modal": m["f1_modal_Hz"], "modal": m["modal_Hz"],
                             "f_rayleigh_z": m["f_rayleigh_z_Hz"], "f_rayleigh_y": m["f_rayleigh_y_Hz"],
                             "ratio": ratio})
            factor = min(1.0, quantile(ratios, 0.1)) if ratios else 0.95
            result["samples"][key] = rows
            result["factors"][key] = {"c": factor, "ratio_min": min(ratios) if ratios else None,
                                      "ratio_median": statistics.median(ratios) if ratios else None,
                                      "ratio_max": max(ratios) if ratios else None, "n": len(ratios)}
            if ratios:
                self.log(f"  {key}: modal/Rayleigh ratio min {min(ratios):.3f} median {statistics.median(ratios):.3f} max {max(ratios):.3f} -> c={factor:.3f}")
        self.state["calibration"] = result["factors"]
        self._save("calibration", result)
        self.save_state()
        return result

    # ---- stage: search (multi-fidelity loop) --------------------------------------
    @staticmethod
    def thin(inds, k):
        """Pick up to k well-spread feasible front members (by mass)."""
        inds = sorted(moo.pareto_front(inds), key=lambda i: i.f[0])
        if len(inds) <= k:
            return inds
        return [inds[round(j * (len(inds) - 1) / (k - 1))] for j in range(k)]

    def run_nsga(self, fam, level, corr, cal, pop, gens, seeds, tag, limits=None):
        # The generation position is (seed, family, tag): the same call regenerates the same designs, and an interrupted run replays its evaluations from the ledger.
        rng = random.Random(f"{self.seed}-{fam.key}-{tag}")
        evaluate = self.make_problem(fam, level, corr, cal, limits)
        history = []

        def on_gen(g, population, archive):
            front = moo.pareto_front(population)
            hv = moo.hypervolume_2d([i.f for i in front], HV_REF)
            feas = sum(1 for i in population if i.cv == 0)
            best = min((i.f[0] for i in front), default=float("nan"))
            history.append({"gen": g, "hv": hv, "feasible": feas, "front": len(front), "best_mass": best})
            self.log(f"  {fam.key}/{tag} gen {g:2d}: feasible {feas}/{len(population)}  front {len(front):2d}  lightest {best * 1e3:6.1f} g  HV {hv * 1e6:.3f}")
            if self.interrupted:
                raise KeyboardInterrupt

        popn, archive, = moo.nsga2(evaluate, fam.bounds(), pop, gens, rng, seeds=seeds, on_generation=on_gen)
        return popn, archive, history

    @staticmethod
    def serial(inds):
        return [{"x": i.x, "f": i.f, "cv": i.cv, "info": i.info} for i in inds]

    def promote(self, fam, front, cal, limits, level="F1"):
        """Re-evaluate front designs on the refined mesh; returns (promoted list, corrections). ``level`` is the family's screening fidelity.
        Open sections are compared on the TRUE lowest mode at both levels."""
        farm = self.family_farm(fam.key)
        modal = POL.policy_for(fam.key).beam_role == POL.ADVISORY
        lim = limits or DEFAULT_LIMITS
        designs = [fam.as_dict(i.x) for i in front]
        # The refined evaluation carries the single-solve buckling screen of both load patterns: an ordering key for the verification (never a gate or a rejection).
        hi = farm.evaluate_many(designs, "F3", modal="buckling")
        lo = farm.evaluate_many(designs, level, modal=modal and level == "F2")
        cal = 1.0 if modal else cal
        ratios = {"disp": [], "vm": []}
        promoted = []
        for ind, a, b in zip(front, lo, hi):
            if not (a["ok"] and b["ok"]):
                continue
            ma, mb = a["metrics"], dict(b["metrics"])
            if modal:
                mb["f1_rayleigh_Hz"] = mb["f1_modal_Hz"]
            ratios["disp"].append(max(mb["disp_z_m"] / ma["disp_z_m"], mb["disp_y_m"] / ma["disp_y_m"]))
            ratios["vm"].append(max(mb["nominal_stress_z_Pa"], mb["nominal_stress_y_Pa"]) / max(ma["nominal_stress_z_Pa"], ma["nominal_stress_y_Pa"]))
            g = classify(mb, fam, cal, limits)
            feasible = all(v >= 0 for v in g.values())
            if modal:
                feasible = feasible and SC.violation(mb, fam.key, b["design"], lim, None) == 0.0     # stress combined with the nominal shear, as certified
            screen = mb.get("buckling_screen") or {}
            promoted.append({"x": ind.x, "design": b["design"], "id": R.candidate_id(fam.key, b["design"]), "mass_cad_kg": self.cad_mass(fam, b["design"]),
                             "screen": ma, "screen_level": level, "F1": ma, "F3": mb, "g_F3": g, "feasible_F3": feasible, "buckling_screen_factor": screen.get("factor")})
        corr = discrepancy.calibrate([p["x"] for p in promoted], ratios)
        return promoted, corr

    def register_promoted(self, fam, promoted):
        for p in promoted:
            status = R.SCREENED if p["feasible_F3"] else R.INFEASIBLE
            pess, opt = self.displacement_band(fam.key)
            disp = abs(p["F3"]["disp_z_m"])
            low, high = disp * (1 - pess), disp * (1 + opt)
            if SC.out_of_range(fam.key, p["design"], self.screening_domain(fam.key)):
                low, high = R.UNSUPPORTED_LOW, R.UNSUPPORTED_HIGH
            rec = R.record(fam.key, p["design"], status, mass_kg=p["mass_cad_kg"], disp_m=disp, disp_opt_m=low, disp_cons_m=high,
                           cv=0.0 if status == R.SCREENED else sum(max(0.0, -v) for v in p["g_F3"].values()) or 1e-6, level="F3",
                           reason=None if status == R.SCREENED else "F3_VIOLATION", promoted=True)
            self.archive.put(rec, "promoted:F3")

    def stage_search(self, key, pop=None, gens=None, rounds=None, refine_pop=None, refine_gens=None, promote=None,
                     limits=None, tag="nominal", seeds=None, start_corr=None):
        s = self.settings
        pop, gens, rounds = pop or s.pop, gens or s.gens, rounds or s.rounds
        refine_pop, refine_gens, promote = refine_pop or s.refine_pop, refine_gens or s.refine_gens, promote or s.promote
        name = f"search-{key}" if tag == "nominal" else f"search-{key}-{tag}"
        cached = self._load(name)
        if cached:
            if tag == "nominal":
                self.state["corrections"][key] = cached["corrections"]
                self.save_state()
            return cached
        fam, cal = P.FAMILIES[key], self.cal(key)
        corr = start_corr
        level = POL.policy_for(key).screening_level
        out = {"family": key, "calibration": cal, "rounds": [], "level": level, "limits": limits or DEFAULT_LIMITS, "tag": tag}
        seeds = seeds or [[DEFAULTS[key][n] for n in fam.names()]]
        register = tag == "nominal"          # tightened-limit searches do not change what a design IS at the default limits
        with self.stage(f"{name}"):
            for r in range(rounds):
                self.log(f"search {key}/{tag} round {r}: NSGA-II on {level} (corrections: {corr})")
                n_pop, n_gen = (pop, gens) if r == 0 and not seeds[1:] else (refine_pop, refine_gens)
                popn, archive, hist = self.run_nsga(fam, level, corr, cal, n_pop, n_gen, seeds, f"{tag}{r}", limits)
                if register:
                    self.register_population(fam, level, archive, f"{tag}{r}")
                front = self.thin(popn, promote)
                if not front:
                    self.log(f"  {key}: no feasible design in round {r}")
                    out["rounds"].append({"round": r, "history": hist, "archive": self.serial(archive), "promoted": []})
                    break
                self.log(f"  promoting {len(front)} front designs to F3")
                promoted, new_corr = self.promote(fam, front, cal, limits, level)
                if register:
                    self.register_promoted(fam, promoted)
                feas = sum(1 for p in promoted if p["feasible_F3"])
                self.log(f"  F3/{level} discrepancy (90th pct): disp x{new_corr.get('disp', 1):.3f}  vm x{new_corr.get('vm', 1):.3f}; {feas}/{len(promoted)} promoted designs feasible at F3")
                out["rounds"].append({"round": r, "history": hist, "archive": self.serial(archive),
                                      "promoted": promoted, "corrections": new_corr, "applied_corrections": corr})
                corr = new_corr
                seeds = [p["x"] for p in promoted]
            out["corrections"] = corr or {}
            if tag == "nominal":
                self.state["corrections"][key] = out["corrections"]
                self.save_state()
            self._save(name, out)
            self.archive.save()
        return out

    # ---- stage: verify -------------------------------------------------------------
    def certify_candidate(self, key, design, lim, tag, solid="policy"):
        """One certification through the policy chain, resumable: the record of a definitive outcome is kept (a restart does not even open a host for it) and
        every study inside is cached by itself, so an interruption costs at most the studies that were running."""
        self.family_farm(key)             # bases and id maps exist (a resumed campaign has not built them yet)
        cid = R.candidate_id(key, design)
        lim_tag = hashlib.sha1(json.dumps(lim, sort_keys=True).encode()).hexdigest()[:6]
        path = self.out / "certs" / f"{cid}-{lim_tag}-{solid}-{self.code[:6]}.json"
        saved = read_json(path)
        if saved and saved.get("outcome") in ("GLOBAL_PASS", "INFEASIBLE", "UNVERIFIED"):
            with self.lock:
                self.certs["reused"] += 1
            self.event("certification_reused", candidate=cid, outcome=saved["outcome"])
            return saved
        self.event("certification_start", candidate=cid, family=key, tag=tag)
        began = time.monotonic()
        # The budget key is the candidate identity: its studies share the measured slowness and the decision to deny extensions.
        gates = certification.certify(self.exe, self.bases[key], self.maps[key], design, self.out / "evidence" / key, cid, compute=self.compute, gpu_slots=self.gpu_slots,
                                      timeout=3 * self.solve_timeout, limits=lim, deadline=self.deadline, store=self.store, budget=self.budget, solid=solid, regions=False)
        gates["seconds"] = time.monotonic() - began
        gates["candidate"] = cid
        with self.lock:
            self.certs["run"] += 1
        if gates["outcome"] in ("GLOBAL_PASS", "INFEASIBLE", "UNVERIFIED"):
            atomic_json(path, gates)
        self.event("certification_end", candidate=cid, outcome=gates["outcome"], reason=gates["reason"], seconds=gates["seconds"])
        return gates

    def archive_certification(self, key, design, gates, f3, lim):
        """Evidence of a certification enters the archive: GLOBAL_PASS, INFEASIBLE (a certain gate FAIL), or the attempt on a still-SCREENED candidate."""
        if lim != DEFAULT_LIMITS and not gates["verified"]:
            return                        # failing the TIGHTENED limits says nothing about the design at the requirement; passing them implies passing the requirement
        fam = P.FAMILIES[key]
        cid = R.candidate_id(key, design)
        mass = self.cad_mass(fam, design)
        disp = gates["gates"].get("displacement_vertical", {})
        if gates["verified"] and "fine" in disp:
            rec = R.record(key, design, R.GLOBAL_PASS, mass_kg=mass, disp_m=abs(disp["fine"]), disp_opt_m=abs(disp["optimistic"]), disp_cons_m=abs(disp["conservative"]),
                           level="GLOBAL_PASS", reason="ALL_EXPLICIT_GATES_PASSED", attempted=True, certification_seconds=gates.get("seconds"))
        elif gates["outcome"] == "INFEASIBLE":
            failing = next((n for n, g in gates["gates"].items() if g["status"] == "FAIL"), "gate")
            rec = R.record(key, design, R.INFEASIBLE, mass_kg=mass, disp_m=abs(f3["disp_z_m"]), cv=1e-6, level="GLOBAL_PASS", reason=f"GATE_FAIL:{failing}", attempted=True)
        else:
            self.archive.mark_attempt(cid, gates["outcome"], gates["reason"], gates.get("open_gates"))
            return
        self.archive.put(rec, f"certified:{gates['outcome']}")

    def assess(self, key, cands, lim, tag):
        """Certify a batch of candidates concurrently (the shared pool bounds the number of simultaneous evidence chains) and add the modal diagnostics."""
        farm = self.family_farm(key)
        designs = [c["design"] for c in cands]
        modal2 = farm.evaluate_many(designs, "F2", modal=True)
        modal3 = farm.evaluate_many(designs, "F3", modal=True)
        futures = [self.cert_pool.submit(self.certify_candidate, key, d, lim, tag) for d in designs]
        rows = []
        for i, (c, future) in enumerate(zip(cands, futures)):
            gates = future.result()
            row = {"id": R.candidate_id(key, c["design"]), "name": R.candidate_name(key, c["design"]), "design": c["design"], "x": c["x"], "mass_cad_kg": c["mass_cad_kg"],
                   "F3": c["F3"], "screen": c.get("screen", c.get("F1")), "screen_level": c.get("screen_level", "F1"), "g_F3": c["g_F3"]}
            m2, m3 = modal2[i], modal3[i]
            if m2["ok"] and m3["ok"]:       # diagnostic only: the certified frequency is the tracked-mode gate
                f2, f3 = m2["metrics"]["f1_modal_Hz"], m3["metrics"]["f1_modal_Hz"]
                row["modal"] = {"F2": f2, "F3": f3, "all_F3": m3["metrics"]["modal_Hz"], "sensitivity": abs(f3 - f2) / f3, "lower_bound": f3 - abs(f3 - f2),
                                "rayleigh_F3": m3["metrics"]["f1_rayleigh_Hz"]}
            disp = gates["gates"].get("displacement_vertical", {})
            if "conservative" in disp:
                row["disp_upper"] = abs(disp["conservative"])
                row["evidence_factor"] = row["disp_upper"] / abs(c["F3"]["disp_z_m"])
            row["structural_gates"] = gates
            row["verified"] = bool(gates["verified"])
            row["verdict"] = gates["verdict"]
            row["outcome"] = "GLOBAL_PASS" if row["verified"] else gates["outcome"]
            row["reason"] = gates["reason"]
            row["censored"] = gates["outcome"] in R.CENSORED
            rows.append(row)
            self.archive_certification(key, c["design"], gates, c["F3"], lim)
            self.log(f"  cand {row['id']} mass {row['mass_cad_kg'] * 1e3:.1f} g: dF3 {abs(c['F3']['disp_z_m']) * 1e3:.4f}"
                     f" -> d_ub {row.get('disp_upper', float('nan')) * 1e3:.4f} mm  {gates['outcome']} {gates['reason']}  ({gates['seconds']:.0f}s)")
        self.archive.save()
        return rows

    def selective_t10(self, key, row, lim):
        """The solid cross-check of a family winner when the family policy uses the solid selectively (open sections)."""
        policy = POL.policy_for(key)
        if policy.t10 != POL.SELECTIVE:
            return None
        self.family_farm(key)
        began = time.monotonic()
        try:
            out = certification.t10_gate(self.exe, self.bases[key], self.maps[key], row["design"], 900, self.compute, self.gpu_slots, self.deadline, lim,
                                         workdir=self.out / "evidence" / key, tag=f"{row['id']}-selective")
        except LabError as err:
            out = {"status": certification.failure_outcome(err.code), "detail": str(err)}
        out["seconds"] = time.monotonic() - began
        self.event("selective_t10", candidate=row["id"], status=out["status"], seconds=out["seconds"])
        return out

    def verify_candidates(self, key, search, k=None, limits=None, tag="nominal", max_rounds=None):
        """Evidence gate: the lightest F3-feasible designs are certified in batches; the observed discretisation under-prediction is learned and used to re-plan the
        next batch until one design is verified. The first ``family_floor`` rounds of every family always run; later rounds only if no GLOBAL_PASS candidate of
        another family dominates the optimistic ideal point of this one (ranking.cost_skip), recorded as COST_SKIP."""
        s = self.settings
        lim = limits or DEFAULT_LIMITS
        k = k or s.verify_k[key]
        max_rounds = max_rounds or s.verify_rounds
        seen, pool = set(), []
        for rnd in reversed(search["rounds"]):
            for p in rnd.get("promoted", []):
                sig = tuple(round(v, 4) for v in p["x"])
                if sig not in seen:
                    seen.add(sig)
                    pool.append(p)
        # Order: candidates whose single-solve buckling factor at F3 has a comfortable margin over the requirement first, each group lightest first. The factor of a coarse level
        # is neither a gate nor a rejection (it can follow another mode): it only avoids spending a ladder of minutes on a design that obviously buckles before a plausible one.
        required = P.BUCKLING_FACTOR_MIN * s.buckling_order_margin
        feasible = sorted((p for p in pool if p["feasible_F3"]), key=lambda p: (0 if (p.get("buckling_screen_factor") or 0.0) >= required else 1, p["mass_cad_kg"], p["id"]))
        result = {"family": key, "tag": tag, "limits": lim, "candidates": [], "winner": None, "rounds": [], "pool": len(pool), "feasible_F3": len(feasible), "cost_skip": None,
                  "order": {"rule": f"buckling screen factor >= {required:g} first, then mass", "preferred": sum(1 for p in feasible if (p.get("buckling_screen_factor") or 0.0) >= required)}}
        if not feasible:
            self.log(f"verify {key}/{tag}: no F3-feasible candidate in {len(pool)} promoted designs")
            return result
        tested, factor = set(), 1.0
        for rnd in range(max_rounds):
            if rnd >= s.family_floor and s.dominance == "certified" and lim == DEFAULT_LIMITS:
                decision = R.cost_skip(self.archive.all(), key)
                if decision["skip"]:
                    result["cost_skip"] = decision
                    self.event("cost_skip", family=key, **{k_: decision[k_] for k_ in ("leader", "reason")})
                    self.log(f"verify {key}/{tag}: round {rnd} skipped for cost: {decision['note']} (leader {decision['leader']})")
                    break
            batch = [p for p in feasible if tuple(round(v, 4) for v in p["x"]) not in tested and abs(p["F3"]["disp_z_m"]) * factor <= lim["delta_max"]][:k]
            if not batch:
                break
            tested.update(tuple(round(v, 4) for v in p["x"]) for p in batch)
            self.log(f"verify {key}/{tag} round {rnd}: {len(batch)} candidates (anticipated evidence factor x{factor:.3f})")
            rows = self.assess(key, batch, lim, tag)
            result["candidates"] += rows
            factors = [r["evidence_factor"] for r in result["candidates"] if "evidence_factor" in r]
            censored = sum(1 for r in result["candidates"] if r["censored"])
            # Survivor bias: candidates that time out do not contribute a factor. When many are censored the median is optimistic: use the largest observed factor instead.
            heavy = censored > 0 and censored / len(result["candidates"]) >= 0.25
            factor = (max(1.0, max(factors)) if heavy else max(1.0, statistics.median(factors))) if factors else factor
            result["rounds"].append({"round": rnd, "n": len(rows), "factor_after": factor, "censored_so_far": censored, "factor_rule": "max (censoring >= 25 %)" if heavy else "median"})
            if any(r["verified"] for r in rows):
                break
        for extra in range(s.completion_rounds if any(r["verified"] for r in result["candidates"]) else 0):
            # Completion: the winner is the lightest candidate that was PROVED, not the lightest that exists. One more round for the untested designs lighter than it, ignoring the
            # buckling ordering (which may have postponed a light design whose coarse factor was low).
            winner_mass = min(r["mass_cad_kg"] for r in result["candidates"] if r["verified"])
            lighter = [p for p in sorted(feasible, key=lambda p: (p["mass_cad_kg"], p["id"])) if tuple(round(v, 4) for v in p["x"]) not in tested and p["mass_cad_kg"] < winner_mass
                       and abs(p["F3"]["disp_z_m"]) * factor <= lim["delta_max"]]
            if not lighter:
                break
            if s.dominance == "certified" and lim == DEFAULT_LIMITS and R.cost_skip(self.archive.all(), key)["skip"]:
                break
            batch = lighter[:k]
            tested.update(tuple(round(v, 4) for v in p["x"]) for p in batch)
            self.log(f"verify {key}/{tag} completion round {extra}: {len(batch)} untested candidates lighter than the winner ({winner_mass * 1e3:.1f} g)")
            rows = self.assess(key, batch, lim, tag)
            result["candidates"] += rows
            result["rounds"].append({"round": f"completion{extra}", "n": len(rows), "lighter_than_g": winner_mass * 1e3, "verified": sum(r["verified"] for r in rows)})
        verified = [r for r in result["candidates"] if r["verified"]]
        if verified:
            result["winner"] = min(verified, key=lambda r: (r["mass_cad_kg"], r["id"]))
            if lim == DEFAULT_LIMITS:
                result["winner"]["selective_solid"] = self.selective_t10(key, result["winner"], lim)
        return result

    def best_f3_mass(self, search):
        masses = [p["mass_cad_kg"] for rnd in search["rounds"] for p in rnd.get("promoted", []) if p["feasible_F3"]]
        return min(masses) if masses else None

    def stage_verify(self, families, tag="nominal", limits=None, k=None, max_rounds=None):
        """Families verify concurrently (the shared pool and the GPU slots bound the load). A family whose verification file exists is not redone."""
        suffix = "" if tag == "nominal" else f"-{tag}"
        todo = []
        for key in families:
            if self._load(f"verify-{key}{suffix}"):
                continue
            search = self._load(f"search-{key}{suffix}")
            if search:
                todo.append((key, search))
        if not todo:
            return

        def one(item):
            key, search = item
            with self.stage(f"verify-{key}{suffix}"):
                res = self.verify_candidates(key, search, k=k, limits=limits, tag=tag, max_rounds=max_rounds)
                self._save(f"verify-{key}{suffix}", res)
            return key
        with ThreadPoolExecutor(max_workers=len(todo), thread_name_prefix="verify") as pool:
            futures = [pool.submit(one, item) for item in todo]
            errors = []
            for future in futures:
                try:
                    future.result()
                except BaseException as err:          # the other families finish (their studies are cached either way); the failure is re-raised below
                    errors.append(err)
        if errors:
            raise errors[0]
        self.archive.save()

    def overall_winner(self, tag="nominal"):
        best = None
        for key in P.FAMILIES:
            v = self._load(f"verify-{key}" if tag == "nominal" else f"verify-{key}-{tag}")
            if v and v.get("winner"):
                w = v["winner"]
                if best is None or (w["mass_cad_kg"], w["id"]) < (best[1]["mass_cad_kg"], best[1]["id"]):
                    best = (key, w)
        return best

    # ---- stage: audit of the screening bands ----------------------------------------
    def stage_audit(self, families):
        """The F2 bands against this campaign's own evidence (the rule of screening.GuardBand is declared before the campaign):
        (1) promoted candidates that were certified: was the F2-versus-certified error on the pessimism side inside the band?
        (2) a deterministic sample of the F2 REJECTIONS, re-evaluated at the reference (shell 2.5 mm): is the rejected quantity really violated there?"""
        if self._load("audit"):
            return
        out = {"promoted": {}, "rejected": {}, "buckling_f2": {}}
        with self.stage("audit"):
            for key in families:
                if POL.policy_for(key).beam_role != POL.ADVISORY:
                    continue
                bands = self.screening_bands(key) or {}
                farm = self.family_farm(key)
                rows = []
                verify = self._load(f"verify-{key}") or {}
                for cand in verify.get("candidates", []):
                    gates = cand["structural_gates"]["gates"]
                    screen = cand.get("screen") or {}
                    if not screen or "f1_modal_Hz" not in screen:
                        continue
                    f2 = {name: value for name, value, _, _ in SC.screened_quantities(screen, key, cand["design"], DEFAULT_LIMITS)}
                    refined = {"disp_v": gates.get("displacement_vertical", {}).get("fine"), "stress_v": gates.get("stress_nominal_support_vertical", {}).get("fine"),
                               "stress_l": gates.get("stress_nominal_support_lateral", {}).get("fine"), "f1": gates.get("modal", {}).get("fine")}
                    pairs = {}
                    for name, fine in refined.items():
                        if not fine or name not in f2:
                            continue
                        fine = abs(fine)
                        error = (f2[name] - fine) / fine
                        band = bands.get(name) or {}
                        worse = "higher" if name != "f1" else "lower"
                        toward_worse = error if worse == "higher" else -error
                        pairs[name] = {"f2": f2[name], "certified": fine, "relative_error": error, "pessimism_band": band.get("pessimism"),
                                       "pessimism_miss": band.get("pessimism") is not None and toward_worse > band["pessimism"] + 1e-12}
                        self.guard.add("promoted", pairs[name]["pessimism_miss"], f"{cand['id']}:{name}")
                    rows.append({"id": cand["id"], "verified": cand["verified"], "pairs": pairs})
                out["promoted"][key] = rows
                # rejected sample: deterministic (stable ordering by candidate id), one reference evaluation each
                rejected = sorted((r for r in self.archive.all() if r["family"] == key and r["status"] == R.INFEASIBLE and str(r.get("reason", "")).startswith("F2_")),
                                  key=lambda r: r["id"])[:self.settings.audit_rejections]
                designs = [r["design"] for r in rejected]
                refs = farm.evaluate_many(designs, "REF", modal=True) if designs else []
                checks = []
                for r, ref in zip(rejected, refs):
                    if not ref["ok"]:
                        checks.append({"id": r["id"], "reason": r["reason"], "outcome": ref.get("outcome"), "false_rejection": None})
                        continue
                    m = ref["metrics"]
                    refined = {"disp_z_m": m["disp_z_m"], "nominal_stress_z_Pa": m["nominal_stress_z_Pa"], "nominal_stress_y_Pa": m["nominal_stress_y_Pa"], "f1_modal_Hz": m["f1_modal_Hz"]}
                    quantities = {n: (v > l if up else v < l) for n, v, l, up in SC.screened_quantities(refined, key, r["design"], DEFAULT_LIMITS)}
                    name = r["reason"][3:].lower()
                    false_rejection = not quantities.get(name, False)
                    self.guard.add("rejected", false_rejection, r["id"])
                    checks.append({"id": r["id"], "reason": r["reason"], "violated_at_reference": quantities, "false_rejection": false_rejection})
                out["rejected"][key] = checks
            out["guard"] = self.guard.to_dict()
            self._save("audit", out)
            self._save("guard", self.guard.to_dict())
        return out

    # ---- stage: trap ---------------------------------------------------------------
    def stage_trap(self, families=None, pop=None, gens=None):
        if self._load("trap"):
            return
        pop, gens = pop or self.settings.trap_pop, gens or self.settings.trap_gens
        key = "box"
        fam, farm = P.FAMILIES[key], self.family_farm(key)
        with self.stage("trap"):
            self.log("trap: NSGA-II on linear tetrahedra (T4), naive calibration c=1")
            x0 = [DEFAULTS[key][n] for n in fam.names()]
            popn, archive, hist = self.run_nsga(fam, "T4", None, 1.0, pop, gens, [x0], "trap")
            front = self.thin(popn, 16)
            designs = [fam.as_dict(i.x) for i in front]
            truth = farm.evaluate_many(designs, "F3")
            rows, cal = [], self.cal(key)
            for ind, rec in zip(front, truth):
                if not rec["ok"]:
                    continue
                pred = ind.info["metrics"]
                real = rec["metrics"]
                g = classify(real, fam, cal)
                rows.append({"design": rec["design"], "pred_mass": pred["mass_kg"], "real_mass": real["mass_kg"],
                             "pred_disp": pred["disp_z_m"], "real_disp": real["disp_z_m"],
                             "pred_f1": pred["f1_rayleigh_Hz"], "real_f1": cal * real["f1_rayleigh_Hz"],
                             "pred_vm": max(pred["nominal_stress_z_Pa"], pred["nominal_stress_y_Pa"]), "real_vm": max(real["nominal_stress_z_Pa"], real["nominal_stress_y_Pa"]),
                             "g_real": g, "violates": any(v < 0 for v in g.values())})
            verdict = {"n": len(rows), "violating": sum(r["violates"] for r in rows),
                       "worst_disp_ratio": max(r["real_disp"] / r["pred_disp"] for r in rows) if rows else None,
                       "worst_deflection_excess": max((r["real_disp"] - P.DELTA_MAX_M) / P.DELTA_MAX_M for r in rows) if rows else None,
                       "lightest_claimed_g": min(r["pred_mass"] for r in rows) * 1e3 if rows else None}
            if rows:
                self.log(f"trap: {verdict['violating']}/{verdict['n']} T4-'optimal' designs actually violate requirements; worst deflection x{verdict['worst_disp_ratio']:.2f} predicted")
            self._save("trap", {"history": hist, "archive": self.serial(archive), "rows": rows, "summary": verdict})

    # ---- stage: robust -------------------------------------------------------------
    @staticmethod
    def anchor_from(gates):
        """Certified nominal bounds of the four responses (deflection, frequency, stress in both load cases): the level the robustness statement is anchored to."""
        g = gates["gates"]
        try:
            return {"disp": abs(g["displacement_vertical"]["conservative"]), "f1": g["modal"]["conservative"],
                    "stress_v": g["stress_nominal_support_vertical"]["conservative"], "stress_l": g["stress_nominal_support_lateral"]["conservative"]}
        except KeyError:
            return None

    def monte_carlo(self, key, design, n_geometry=None, n_scale=None, seed_tag="mc", cal=None, limits=None, anchor=None):
        """Tolerance Monte Carlo (robust.py states what it can and cannot claim). Geometry is sampled through the lab at F2 (true mode for open sections); E, density
        and load scale the linear response exactly. Numerical failures are counted apart from physical ones."""
        fam, farm = P.FAMILIES[key], self.family_farm(key)
        n_geometry = n_geometry or self.settings.robust_geometry
        n_scale = n_scale or self.settings.robust_scale
        lim = limits or DEFAULT_LIMITS
        cal = cal or self.cal(key)
        rng = random.Random(f"{self.seed}-{key}-{seed_tag}")
        # Open sections: the lowest MODE of the shell (torsion or coupled) carries the frequency; E and rho scale it by sqrt(E/rho) exactly in the linear model.
        modal = POL.policy_for(key).beam_role == POL.ADVISORY
        nominal = farm.evaluate_many([design], "F2", modal=modal)[0]
        if not nominal["ok"]:
            return {"ok": False, "outcome": "UNVERIFIED", "reason": "nominal numerical solve failed"}
        samples, tries = [], 0
        while len(samples) < n_geometry and tries < n_geometry * 20:
            tries += 1
            d = {n: v + max(-self.TOL_MM["clip"], min(self.TOL_MM["clip"], rng.gauss(0, self.TOL_MM["sigma"])))
                 for n, v in design.items()}
            if all(m >= 0 for _, m in fam.geometry_checks(d)):
                samples.append(d)
        recs = farm.evaluate_many(samples, "F2", modal=modal)

        def frequency_of(m):
            return m["f1_modal_Hz"] if modal else cal * m["f1_rayleigh_Hz"]
        records = [{"ok": r["ok"], "metrics": r.get("metrics"), "outcome": r.get("outcome"), "error": r.get("error")} for r in recs]
        result = ROB.assess(records, nominal["metrics"], lim, rng, anchor=anchor, frequency_of=frequency_of, n_scale=n_scale, scale_cv=self.SCALE_CV,
                            target=self.settings.robust_target)
        result.update(ok=bool(result["evaluated"]), seed=f"{self.seed}-{key}-{seed_tag}", tolerance_mm=self.TOL_MM, anchored="certified bounds" if anchor else "F2 values (no certificate)",
                      frequency_basis="true lowest shell mode" if modal else "calibrated Rayleigh estimate", reliability=(result.get("model") or {}).get("estimate"),
                      n=result["evaluated"] * n_scale, failure=result.get("failure_fraction_model"))
        return result

    def candidates_satisfying(self, lim):
        """Certified candidates whose GLOBAL_PASS bounds meet the (tightened) limits: the nominal winner is the lightest certified design, so if it already meets them it is
        also the robust optimum within the certified set."""
        out = []
        for key in P.FAMILIES:
            v = self._load(f"verify-{key}")
            for c in (v or {}).get("candidates", []):
                if not c["verified"]:
                    continue
                g = c["structural_gates"]["gates"]
                anchor = self.anchor_from(c["structural_gates"])
                if anchor and anchor["disp"] <= lim["delta_max"] and anchor["f1"] >= lim["f_min"] and max(anchor["stress_v"], anchor["stress_l"]) <= lim["sigma_allow"]:
                    out.append((key, c))
        return sorted(out, key=lambda kc: (kc[1]["mass_cad_kg"], kc[1]["id"]))

    def stage_robust(self, families, target=None):
        if self._load("robust"):
            return
        with self.stage("robust"):
            winners = {}
            for key in families:
                v = self._load(f"verify-{key}")
                if v and v.get("winner"):
                    winners[key] = v["winner"]
            if not winners:
                self.log("robust: no verified nominal winner; skipping")
                self._save("robust", {"outcome": "NO_VERIFIED_CANDIDATE"})
                return
            out = {"family_winners": {}, "tightened": None, "target": target or self.settings.robust_target}
            for key, w in winners.items():            # every family's winner gets the statement: cheap, and it makes the families comparable
                mc = self.monte_carlo(key, w["design"], seed_tag="nominal", anchor=self.anchor_from(w["structural_gates"]))
                out["family_winners"][key] = {"id": w["id"], "design": w["design"], "mass_cad_kg": w["mass_cad_kg"], "mc": mc}
                if mc.get("ok"):
                    self.log(f"robust {key} {w['id']}: {mc['statement']}")
            key0, row0 = self.overall_winner()
            mc0 = out["family_winners"][key0]["mc"]
            out["nominal"] = {"family": key0, "id": row0["id"], "design": row0["design"], "mass_kg": row0["mass_cad_kg"], "mc": mc0}
            if not mc0.get("ok"):
                out["outcome"] = "UNVERIFIED"
                self._save("robust", out)
                return
            st = mc0["stats"]
            # Margin calibration: shrink the admissible limits by the 99 % spread seen in the Monte Carlo.
            cv_d = st["disp"]["std"] / st["disp"]["mean"]
            cv_f = st["f1"]["std"] / st["f1"]["mean"]
            lim = {"delta_max": P.DELTA_MAX_M / (1 + Z_99 * cv_d), "f_min": P.F1_MIN_HZ * (1 + Z_99 * cv_f), "sigma_allow": P.SIGMA_ALLOW}
            self.log(f"  tightened limits: deflection <= {lim['delta_max'] * 1e3:.3f} mm, f1 >= {lim['f_min']:.1f} Hz")
            out["tightened"] = {"limits": lim, "cv": {"disp": cv_d, "f1": cv_f}}
            satisfying = self.candidates_satisfying(lim)
            out["certified_candidates_meeting_tightened_limits"] = [c["id"] for _, c in satisfying]
            robust_key, robust_row, source = None, None, None
            if satisfying:
                robust_key, robust_row = satisfying[0]
                source = "lightest certified candidate whose certified bounds meet the tightened limits"
            if self.settings.robust_search == "always" or not satisfying:
                search_nom = self._load(f"search-{key0}")
                seeds = [p["x"] for rnd in search_nom["rounds"] for p in rnd.get("promoted", [])][-18:]
                self.stage_search(key0, limits=lim, tag="robust", seeds=seeds or None, start_corr=search_nom["corrections"])
                self.stage_verify([key0], tag="robust", limits=lim, k=self.settings.robust_k, max_rounds=self.settings.robust_rounds)
                ver = self._load(f"verify-{key0}-robust") or {}
                out["tightened_search"] = {"family": key0, "pool": ver.get("pool"), "feasible_F3": ver.get("feasible_F3"), "candidates": [c["id"] for c in ver.get("candidates", [])],
                                           "winner": (ver.get("winner") or {}).get("id")}
                if ver.get("winner") and (robust_row is None or ver["winner"]["mass_cad_kg"] < robust_row["mass_cad_kg"] or source is None):
                    robust_key, robust_row, source = key0, ver["winner"], "winner of the tightened-limit search and verification"
            if robust_row is not None:
                mc = self.monte_carlo(robust_key, robust_row["design"], seed_tag="robust", anchor=self.anchor_from(robust_row["structural_gates"]))
                out["robust"] = {"family": robust_key, "id": robust_row["id"], "design": robust_row["design"], "mass_kg": robust_row["mass_cad_kg"], "mc": mc, "source": source,
                                 "structural_gates": robust_row["structural_gates"]}
                if mc.get("ok"):
                    self.log(f"  robust winner {robust_row['id']} {robust_row['mass_cad_kg'] * 1e3:.1f} g: {mc['statement']}")
            else:
                self.log("  no certified robust candidate")
            self._save("robust", out)
            self.archive.save()

    # ---- stage: commit -------------------------------------------------------------
    def stage_commit(self, families):
        if self._load("commit"):
            return
        with self.stage("commit"):
            robust = self._load("robust") or {}
            ranked = []
            if robust.get("robust"):
                r = robust["robust"]
                # 'robust' is a claim: it is made only when the sample supports it (robust.py: ROBUST_DEMONSTRATED); otherwise the candidate is published as certified, with the statement.
                label = "robust" if (r.get("mc") or {}).get("status") == "ROBUST_DEMONSTRATED" else "certified"
                ranked.append((r["family"], r["design"], label, r["id"]))
            for key, row in sorted(((k, w) for k in families for w in [((self._load(f"verify-{k}") or {}).get("winner"))] if w), key=lambda kw: (kw[1]["mass_cad_kg"], kw[1]["id"])):
                if not any(item[3] == row["id"] for item in ranked):
                    ranked.append((key, row["design"], "certified", row["id"]))
            if not ranked:
                self.log("commit: nothing verified to commit")
                self._save("commit", {"outcome": "NOTHING_VERIFIED"})
                return
            refused = []
            for key, design, label, cid in ranked:
                # The final candidate must carry EXPLICIT solid evidence (the policy uses the solid selectively for open sections): every study is cached, only the comparison runs.
                gates = self.certify_candidate(key, design, DEFAULT_LIMITS, "final", solid="always")
                t10 = gates["gates"].get("t10", {}).get("status")
                if gates["verified"] and t10 == certification.PASS:
                    record = self.commit_design(key, design, label, gates=gates)
                    mc = (robust.get("robust") or {}).get("mc") if (robust.get("robust") or {}).get("id") == cid else next(
                        (w["mc"] for w in (robust.get("family_winners") or {}).values() if w["id"] == cid), None)
                    record["robustness"] = None if not mc else {"status": mc.get("status"), "statement": mc.get("statement"), "seed": mc.get("seed"), "definition": ROB.DEFINITION}
                    record["selected_from"] = [item[3] for item in ranked]
                    record["refused_before"] = refused
                    self._save("commit", record)
                    return record
                refused.append({"id": cid, "outcome": gates["outcome"], "reason": gates["reason"], "t10": t10})
                self.log(f"commit: {cid} not publishable (outcome {gates['outcome']}, T10 {t10})")
            self._save("commit", {"outcome": "NO_PUBLISHABLE_CANDIDATE", "refused": refused})

    def commit_design(self, key, design, label, save_as="commit", *, gates):
        if not gates.get("verified") or not all(gates.get("verdict", {}).get(name) for name in ("shell_displacement", "shell_stress", "modal", "buckling", "t10")):
            raise ValueError("publication requires explicit shell, modal, buckling and T10 evidence")
        self.family_farm(key)
        cid = R.candidate_id(key, design)
        final_dir = self.out / "final"
        final_dir.mkdir(exist_ok=True)
        project = final_dir / f"{cid}-{label}.lab"
        for p in (project, Path(str(project) + ".writer.lock")):
            if p.is_dir():
                shutil.rmtree(p)
            elif p.exists():
                p.unlink()
        baseline_before = tree_digest(self.bases[key])
        shutil.copytree(self.bases[key], project)
        ids = self.maps[key]
        self.log(f"commit: applying {label} {cid} through draft -> diff -> commit -> save")
        host = LabHost(self.exe, project, "commit", request_timeout=1800, compute=self.compute, solve_timeout=self.solve_timeout)
        record = {"candidate": cid, "name": R.candidate_name(key, design), "family": key, "label": label, "design": design, "project": str(project),
                  "structural_gates": gates, "baseline_digest_before": baseline_before}
        try:
            info = host.open_session(f"Publish verified optimised boom {cid} (draft, review, commit)")
            record["live_revision_before"] = info["live_revision"]
            host.call("draft.create")
            for name, value in design.items():
                host.call("parameter.set", id=ids["parameters"][name], expression=P.fmt_mm(value))
            for load_key, lateral in (("static", False), ("lateral", True), ("buckling", False), ("buckling_lateral", True)):
                for load_id, spec in zip(ids.get(f"{load_key}_loads", []), P.load_specs(key, design, lateral)):
                    host.call("structural.load.set", id=load_id, **spec)   # the wall resultants follow the committed walls
            # The committed results are the family's screening model: the beam for the box, the shell F2 working mesh for I and channel (the beam is advisory there).
            policy = POL.policy_for(key)
            # The box is published with the beam of its screening level (F1). It used to be published as a SOLID of 15 mm elements although the record called it a beam: the static solves
            # passed, the modal solve of a 1.2 mm-web box stagnated after 430 s (Campaign 1, box-291f30f1) and the final commit failed.
            size, idealization = (POL.f2_size_m(policy, design), 2) if policy.beam_role == POL.ADVISORY else (LEVELS["F1"].size_m, LEVELS["F1"].idealization)
            for study in (ids["static_study"], ids["lateral_study"], ids["modal_study"]):
                host.call("structural.study.set", id=study, size=size, element_order=2, preconditioner=4, idealization=idealization)
            if idealization == 1:
                # a beam is clamped at a single node, so its rotations must be fixed too (a solid or a shell is restrained through the nodes of the face; the base project clamps translations only)
                for name in ("static", "lateral", "modal"):
                    host.call("structural.bc.set", id=ids[f"{name}_clamp"], mask=63)
            record["committed_model"] = {"idealization": "shell" if idealization == 2 else "beam", "size_m": size}
            if key == "channel":
                for name, value in ids.items():
                    if name.endswith("_idealization"):
                        host.call("structural.idealization.set", id=value, oy=design["bf"] / 2000)
            for study in (ids["buckling_study"], ids["buckling_lateral_study"]):
                host.call("structural.study.set", id=study, size=0.0025, preconditioner=4, idealization=2)
            record["draft_diff"] = host.data("draft.diff", offset=0, limit=32)
            results = {}
            for name, study in (("static_vertical", ids["static_study"]), ("static_lateral", ids["lateral_study"])):
                results[name] = host.solve(study, timeout=900)
            results["modal"] = host.solve(ids["modal_study"], timeout=self.solve_timeout)
            results["modal"]["frequencies_Hz"] = host.data("structural.mode.list", id=results["modal"]["id"])["frequencies_Hz"]
            record["final_results"] = results
            committed = host.call("draft.commit")
            record["committed_revision"] = committed.get("current_revision")
            stored = {}
            for name, res in results.items():
                try:
                    stored[name] = host.data("structural.result.store", id=res["id"])
                except LabError as err:
                    stored[name] = {"error": err.message}
            record["stored"] = stored
            record["saved"] = host.call("project.save")["revision"]
            for tool, field_name in (("model_cards.list", "model_cards"), ("warnings.list", "warnings")):
                try:
                    record[field_name] = host.data(tool)
                except LabError as err:
                    record[field_name] = {"error": err.message}
            record["audit"] = host.export_audit()
            record["api_calls"] = host.total_calls
        finally:
            host.close()
        record["verification"] = self.verify_published(project, key, design, record)
        record["baseline_digest_after"] = tree_digest(self.bases[key])
        record["baseline_untouched"] = record["baseline_digest_before"] == record["baseline_digest_after"]
        self._save(save_as, record)
        self.log(f"commit: saved {project.name}; {len(record.get('audit', []))} audited actions; reopen consistent: {record['verification']['consistent']}; baseline untouched: {record['baseline_untouched']}")
        return record

    def verify_published(self, project, key, design, record):
        """Reopen the saved project in a new host and check it against what the audit says was done."""
        checks = {}
        with LabHost(self.exe, project, "reopen", request_timeout=300, compute="cpu") as host:
            host.open_session("Reopen the published project (read only check)")
            items = host.data("parameter.list")["items"]
            by_name = {it["name"]: it for it in items}
            # The CAD expression is the design as text with six significant digits (problem.fmt_mm): the same text the evaluator and every certification study used.
            expected = {n: P.expression_value_m(design[n]) for n in design}
            checks["parameters_match"] = all(abs(by_name[n]["value_SI"] - expected[n]) <= 1e-12 for n in design)
            checks["max_deviation_from_unrounded_design_m"] = max(abs(by_name[n]["value_SI"] - design[n] * 1e-3) for n in design)
            inspect = host.data("project.inspect")
            checks["reopened_revision"] = inspect["revision"]          # a revision number counts history of a session; the content is what the file keeps
            checks["saved_revision_is_the_committed_one"] = str(record.get("saved")) == str(record.get("committed_revision"))
        names = [entry.get("tool") or entry.get("name") or entry.get("action") for entry in record.get("audit", [])]
        sets = sum(1 for n in names if n == "parameter.set")
        checks["audit_actions"] = len(names)
        checks["audit_has_draft_commit_save_in_order"] = ("draft.create" in names and "draft.commit" in names and "project.save" in names and
                                                          names.index("draft.create") < names.index("draft.commit") < names.index("project.save"))
        checks["audit_parameter_sets_match_design"] = sets == len(design)
        checks["consistent"] = all(checks[k] for k in ("parameters_match", "saved_revision_is_the_committed_one", "audit_has_draft_commit_save_in_order", "audit_parameter_sets_match_design"))
        return checks

    # ---- stage: regression fixtures -------------------------------------------------
    FIXTURES = Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "autodesign_regression.json"

    @staticmethod
    def compare_fixture(expected, gates, tolerance):
        """A fixture matches when the outcome and reason are those of the reference run, every expected mode status is the same, and every certified bound
        agrees to the tolerance. Anything else is reported with the deviation, never silently accepted."""
        out = {"outcome": gates["outcome"], "reason": gates["reason"], "outcome_match": gates["outcome"] == expected["outcome"], "reason_match": gates["reason"] == expected["reason"],
               "mode_status": {}, "bounds": {}}
        for gate, status in (expected.get("gate_mode_status") or {}).items():
            actual = gates["gates"].get(gate, {}).get("mode_status")
            out["mode_status"][gate] = {"expected": status, "actual": actual, "match": actual == status}
        for name, value in expected.get("bounds", {}).items():
            actual = gates["gates"].get(name, {}).get("conservative")
            if actual is None:
                out["bounds"][name] = {"expected": value, "actual": None, "match": False}
                continue
            rel = abs(abs(actual) - abs(value)) / abs(value)
            out["bounds"][name] = {"expected": value, "actual": actual, "relative_difference": rel, "match": rel <= tolerance}
        out["match"] = (out["outcome_match"] and out["reason_match"] and all(v["match"] for v in out["mode_status"].values()) and all(v["match"] for v in out["bounds"].values()))
        return out

    def stage_fixtures(self, families=None, names=None):
        """The regression candidates of Phase 20 through the SAME certification path as a campaign candidate (store, budget, pool): the 139.104 g box, a certified
        I-beam and channel, and the extreme channel whose lateral buckling ladder costs 944 s and ends UNVERIFIED (CLUSTER_TRUNCATED)."""
        if self._load("fixtures"):
            return
        spec = json.loads(self.FIXTURES.read_text())
        chosen = {n: f for n, f in spec["fixtures"].items() if (not names or n in names) and (not families or f["family"] in families)}
        with self.stage("fixtures"):
            futures = {}
            for name, fixture in chosen.items():
                self.family_farm(fixture["family"])
                futures[name] = self.cert_pool.submit(self.certify_candidate, fixture["family"], fixture["design"], DEFAULT_LIMITS, f"fixture-{name}")
            out = {"source": spec["source"], "tolerance": spec["tolerance"]["bound_relative"], "fixtures": {}}
            for name, future in futures.items():
                gates = future.result()
                fixture = chosen[name]
                comparison = self.compare_fixture(fixture["expected"], gates, out["tolerance"])
                out["fixtures"][name] = {"id": R.candidate_id(fixture["family"], fixture["design"]), "family": fixture["family"], "design": fixture["design"],
                                         "mass_kg": fixture["mass_kg_cad"], "seconds": gates.get("seconds"), "comparison": comparison, "open_gates": gates.get("open_gates"),
                                         "budget": [{k: d.get(k) for k in ("study", "decision", "granted_s", "seconds", "outcome", "mode_status")} for d in gates.get("budget", {}).get("decisions", [])
                                                    if d.get("kind") == "buckling" or d.get("outcome") == "TIMEOUT"],
                                         "explanation": gates.get("explanation"), "bounds_actual": {n: g.get("conservative") for n, g in gates["gates"].items() if g.get("conservative") is not None}}
                self.log(f"fixture {name}: {gates['outcome']} {gates['reason']} ({gates.get('seconds', 0):.0f}s) match={comparison['match']}")
            out["all_match"] = all(f["comparison"]["match"] for f in out["fixtures"].values())
            self._save("fixtures", out)

    # ---- summary -------------------------------------------------------------------
    def performance(self):
        """Throughput of every fidelity level from the evaluation ledger (solver seconds per evaluation, per worker), and the load of the certification pool."""
        levels = {}
        ledger = self.out / "ledger.jsonl"
        if ledger.exists():
            for line in ledger.read_text().splitlines():
                try:
                    rec = json.loads(line)
                except ValueError:
                    continue
                if not rec.get("ok"):
                    continue
                key = rec["level"] + ("+modal" if rec.get("modal") else "")
                levels.setdefault(key, []).append(rec["metrics"]["seconds"])
        out = {"evaluations": {k: {"n": len(v), "mean_s": statistics.fmean(v), "median_s": statistics.median(v), "max_s": max(v), "per_minute_per_worker": 60 / statistics.fmean(v)}
                               for k, v in sorted(levels.items())}}
        records = self.budget.records or (self._load("budget") or {}).get("records", [])
        busy = sum(r.get("seconds", 0.0) for r in records if r.get("kind") in ("buckling", "static", "modal") and r.get("decision") != "CACHED")
        out["certification_pool"] = {"workers": self.settings.cert_workers, "certifications_run": self.certs["run"], "certifications_reused": self.certs["reused"], "study_seconds": busy}
        by_family = {}
        for r in records:
            if r.get("decision") != "CACHED":
                by_family[r.get("family") or str(r.get("candidate", "")).split("-")[0]] = by_family.get(r.get("family") or str(r.get("candidate", "")).split("-")[0], 0.0) + r.get("seconds", 0.0)
        out["study_seconds_by_family"] = by_family
        out["studies"] = {kind: {"n": sum(1 for r in records if r.get("kind") == kind and r.get("decision") != "CACHED"),
                                 "mean_s": statistics.fmean([r["seconds"] for r in records if r.get("kind") == kind and r.get("decision") != "CACHED"] or [0.0])}
                          for kind in ("static", "modal", "buckling")}
        return out

    def verified_rows(self, key):
        """Every candidate of a family certified in this campaign: the nominal verification and the tightened-limit one (passing stricter limits implies passing the requirement)."""
        rows, seen = [], set()
        for suffix in ("", "-robust"):
            for c in ((self._load(f"verify-{key}{suffix}") or {}).get("candidates", [])):
                if c["verified"] and c["id"] not in seen:
                    seen.add(c["id"])
                    rows.append(c)
        return rows

    def finalist_record(self, key, row, role):
        """The audit trail of one finalist decision: no opaque 'the optimiser selected this'."""
        gates = row["structural_gates"]
        archived = self.archive.get(row["id"]) or {}
        evidence = {name: {k: g.get(k) for k in ("status", "limit", "fine", "conservative", "mode_status", "stress_status", "evidence_strength", "binding", "detail") if g.get(k) is not None}
                    for name, g in gates["gates"].items()}
        return {"id": row["id"], "name": row["name"], "family": key, "role": role, "design_mm": row["design"], "mass_kg": row["mass_cad_kg"], "class": archived.get("status"),
                "reason": gates["reason"], "outcome": gates["outcome"], "stages": [h["event"] for h in archived.get("history", [])],
                "fidelities": {"screening": POL.policy_for(key).screening_level, "beam_role": POL.policy_for(key).beam_role, "promotion": "F3 shell 5 mm",
                               "certification": "shell ladders (displacement/stress 10-2.5 mm; tracked modal; tracked buckling 4 levels)",
                               "t10": ("in the chain" if POL.policy_for(key).t10 == POL.REQUIRED else "selective" if row.get("selective_solid") else "not run")},
                "backend": {"requested": self.compute, "F3_solves": row["F3"].get("backends")}, "evidence": evidence, "open_gates": gates.get("open_gates"),
                "selective_t10": (row.get("selective_solid") or {}).get("status"), "budget": [{k: d.get(k) for k in ("study", "decision", "granted_s", "seconds", "outcome")}
                                                                                         for d in gates.get("budget", {}).get("decisions", []) if d.get("kind") == "buckling"],
                "explanation": gates.get("explanation"), "failure_reason": None if gates["verified"] else gates["reason"]}

    def finalists(self):
        out, seen = [], set()
        for key in P.FAMILIES:
            for suffix, role_name in (("", "certification attempt"), ("-robust", "tightened-limit attempt")):
                v = self._load(f"verify-{key}{suffix}") or {}
                for row in v.get("candidates", []):
                    if row["id"] in seen:
                        continue
                    seen.add(row["id"])
                    out.append(self.finalist_record(key, row, "family winner" if (suffix == "" and (v.get("winner") or {}).get("id") == row["id"]) else role_name))
        robust = self._load("robust") or {}
        commit = self._load("commit") or {}
        for item in out:
            if robust.get("robust", {}).get("id") == item["id"]:
                mc = robust["robust"]["mc"]
                item["robustness"] = {"status": mc.get("status"), "statement": mc.get("statement"), "source": robust["robust"].get("source"), "seed": mc.get("seed")}
            elif item["id"] in (robust.get("family_winners") or {}) or any(w["id"] == item["id"] for w in (robust.get("family_winners") or {}).values()):
                mc = next(w["mc"] for w in robust["family_winners"].values() if w["id"] == item["id"])
                item["robustness"] = {"status": mc.get("status"), "statement": mc.get("statement"), "seed": mc.get("seed")}
            if commit.get("candidate") == item["id"]:
                item["commit"] = {"project": commit.get("project"), "committed_revision": commit.get("committed_revision"), "saved_revision": commit.get("saved"),
                                  "reopen_consistent": commit.get("verification", {}).get("consistent"), "baseline_untouched": commit.get("baseline_untouched"),
                                  "audited_actions": len(commit.get("audit", [])), "label": commit.get("label")}
        return out

    def totals(self, out):
        fam = out["families"]
        keys = ("generated", "unique_candidates", "rejected_at_screening", "promoted_to_F3", "feasible_at_F3", "refined_shell_solves", "certification_attempts", "certified", "infeasible",
                "unverified", "buckling_verifications", "t10_selective", "t10_in_chain")
        total = {k: sum(f[k] for f in fam.values()) for k in keys}
        total["certified_unique"] = sum(f["certified_total"] for f in fam.values())
        total["censored_attempts"] = {o: sum(f["censored_attempts"].get(o, 0) for f in fam.values()) for o in R.CENSORED}
        total["screening_censored"] = sum(sum(v.values()) for v in R.censored_counts(self.archive.all()).values())
        total["robust_evaluations"] = out["robust_evaluations"]
        total["timeouts"] = total["censored_attempts"]["TIMEOUT"]
        total["solver_failures"] = total["censored_attempts"]["SOLVER_FAILED"] + (self._load("run_stats") or {}).get("failures", 0)
        return total

    def summarize(self):
        """The metrics of a campaign (docs/AUTODESIGN_CERTIFICATION_POLICY.md): everything counted from the persisted evidence."""
        out = {"families": {}, "seed": self.seed, "settings": self.settings.to_dict()}
        records = self.archive.all()
        farm_stats = {}
        run_stats = self._load("run_stats") or {}
        for key in P.FAMILIES:
            mine = [r for r in records if r["family"] == key]
            search = self._load(f"search-{key}") or {}
            verify = self._load(f"verify-{key}") or {}
            evaluated = sum(len(r.get("archive", [])) for r in search.get("rounds", []))
            promoted = [p for r in search.get("rounds", []) for p in r.get("promoted", [])]
            cands = verify.get("candidates", [])
            decisions = {}
            for r in mine:
                if str(r.get("reason") or "").startswith("F2_"):
                    decisions["rejected_at_F2"] = decisions.get("rejected_at_F2", 0) + 1
            screening_counts = {}
            for r in mine:
                s = (r.get("screening") or {}).get("decision")
                if s:
                    screening_counts[s] = screening_counts.get(s, 0) + 1
            out["families"][key] = {
                "generated": evaluated, "unique_candidates": len(mine), "status_counts": self.archive.counts().get(key, {}),
                "f2_screening_decisions": screening_counts, "rejected_at_screening": decisions.get("rejected_at_F2", 0),
                "promoted_to_F3": len(promoted), "feasible_at_F3": sum(1 for p in promoted if p["feasible_F3"]),
                "refined_shell_solves": len(promoted) + len(cands),
                "certification_attempts": len(cands), "certified": sum(1 for c in cands if c["verified"]),
                "infeasible": sum(1 for c in cands if c["outcome"] == "INFEASIBLE"), "unverified": sum(1 for c in cands if c["outcome"] == "UNVERIFIED"),
                "censored_attempts": {o: sum(1 for c in cands if c["outcome"] == o) for o in R.CENSORED if any(c["outcome"] == o for c in cands)},
                "buckling_verifications": sum(2 for c in cands if "buckling_vertical" in c["structural_gates"]["gates"]),
                "t10_selective": 1 if (verify.get("winner") or {}).get("selective_solid") else 0,
                "t10_in_chain": sum(1 for c in cands if c["structural_gates"]["gates"].get("t10", {}).get("status") in ("PASS", "FAIL", "UNVERIFIED")
                                    and c["structural_gates"]["gates"]["t10"].get("status") != "NOT_REQUIRED"),
                "cost_skip": verify.get("cost_skip"),
                "certified_total": len(self.verified_rows(key)),
                "best_certified_mass_kg": min((c["mass_cad_kg"] for c in self.verified_rows(key)), default=None),
                "best_certified": min(self.verified_rows(key), key=lambda c: (c["mass_cad_kg"], c["id"]), default={}).get("id"),
                "best_certified_nominal_verification": (verify.get("winner") or {}).get("id")}
        out["fronts"] = self.archive.fronts()
        out["censored"] = R.censored_counts(records)
        out["budget"] = self.budget.summary()
        out["store"] = dict(self.store.stats)
        out["guard"] = self.guard.to_dict()
        out["gpu"] = self.gpu_slots.report()
        if self.readonly:        # a report process has no live counters: take them from the last invocation that closed and from the persisted budget
            last = next((i for i in reversed(self.manifest["invocations"]) if i.get("gpu")), {})
            out["gpu"], out["store"] = last.get("gpu", out["gpu"]), last.get("store", out["store"])
            saved = self._load("budget")
            if saved:
                out["budget"] = {k: v for k, v in saved.items() if k != "records"}
        out["farm"] = run_stats
        out["robust_evaluations"] = len(((self._load("robust") or {}).get("family_winners") or {})) + (1 if (self._load("robust") or {}).get("robust") else 0)
        out["overall_best"] = None
        best = min(((c["mass_cad_kg"], c["id"], key) for key in P.FAMILIES for c in self.verified_rows(key)), default=None)
        if best:
            out["overall_best"] = {"family": best[2], "id": best[1], "mass_kg": best[0]}
        out["finalists"] = self.finalists()
        out["totals"] = self.totals(out)
        out["performance"] = self.performance()
        out["stage_seconds"] = {name: round(v.get("seconds", 0.0), 1) for name, v in self.manifest["stages"].items()}
        out["wall_seconds_this_invocation"] = time.time() - self.t0
        out["invocations"] = self.manifest["invocations"]
        # An invocation killed without cleanup has no end: it is taken to end when the next one started (the restart followed the kill), an upper bound.
        invocations = self.manifest["invocations"]
        out["invocation_seconds"] = [(i.get("ended") or (invocations[n + 1]["started"] if n + 1 < len(invocations) else time.time())) - i["started"] for n, i in enumerate(invocations)]
        out["wall_seconds_all_invocations"] = sum(out["invocation_seconds"])
        return out

