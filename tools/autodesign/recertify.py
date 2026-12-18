#!/usr/bin/env python3
"""Phase 23E-C / 23F-B: re-audit of historical certificates under the frozen policy (the policy and mesh procedure of the commit that is run: `local_stress.POLICY`). Standard library only.

    python3 tools/autodesign/recertify.py --exe build/cuda/labctl --out tmp/phase23e/audit \
        --campaign build/autodesign/campaign1 --designs box-291f30f1 ibeam-22be8333 ibeam-f77f7cc9 box139 --parallel 2

For every design the complete certification of the frozen pipeline is run again (``certification.certify``: global chain, the T10 comparison, the support
zone and the load-introduction zone in both load cases, ``local="always"``). The results are NEW records (``<out>/records/<id>.json``); the campaign directory
is only read and never written. Nothing here chooses a rule: the policy is whatever ``certification`` / ``local_stress`` hold at the commit that is run, and its hash
is written in every record. A record that already exists is not recomputed (resume), a failed attempt is kept as a record with its error.

Historical state: the campaign archive and certification record of the design (Campaign 1) and, for the 139.104 g box, the Phase 20 fixture and the later
Phase 22 / 23C statuses that the docs record.
"""
import argparse
import json
import os
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import budget as B

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))   # tools/, for host_resources
import host_resources  # noqa: E402
import certification as C
import local_stress as LS
import problem as P
import ranking as R
from bootstrap import bootstrap
from sched import SlotTracker
from store import StudyCache, atomic_json, fingerprint_file, read_json

ROOT = Path(__file__).resolve().parents[2]
BOX139 = {"family": "box", "design": {"W": 25.0, "H": 51.4, "tw": 1.4, "tf": 1.4}}
BOX139_HISTORY = [
    {"phase": "20", "status": "GLOBAL_PASS (recorded as FEASIBLE / ALL_EXPLICIT_GATES_PASSED, all gates PASS incl. T10)", "source": "tests/fixtures/autodesign_regression.json box_C"},
    {"phase": "22", "status": "GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED (finite pad / sleeve fixture changed, support transfer invalid, local refinement unresolved)", "source": "docs/PHASE22_LOAD_BOUNDARY_SUBMODELING_REPORT.md"},
    {"phase": "23C", "status": "LOCAL_UNVERIFIED (raw support peaks 179.3 / 191.9 / 280.7 MPa, linearized path 140.9 / 145.5 / 140.7 MPa)", "source": "docs/PHASE23C_NONLINEAR_SHELL_CORE_HANDOFF.md"},
]


class Monitor(threading.Thread):
    """Peak of the summed resident set of every labctl process and the lowest available memory, sampled every few seconds."""

    def __init__(self, period=5.0):
        super().__init__(daemon=True)
        self.period, self.stop, self.peak_rss_kb, self.min_available_kb, self.samples = period, threading.Event(), 0, None, 0

    def _sample(self):
        """(resident KiB of every labctl process, available KiB or None): /proc on Linux, `ps` and `vm_stat` on macOS."""
        total, available = 0, None
        if os.path.isdir("/proc/self"):
            for entry in os.scandir("/proc"):
                if entry.name.isdigit():
                    try:
                        with open(f"/proc/{entry.name}/comm") as handle:
                            if handle.read().strip() != "labctl":
                                continue
                        with open(f"/proc/{entry.name}/status") as handle:
                            for line in handle:
                                if line.startswith("VmRSS:"):
                                    total += int(line.split()[1])
                    except OSError:
                        pass
            available_bytes = host_resources.available_memory_bytes()   # bounded by the container's cgroup (tools/host_resources.py)
            available = None if available_bytes is None else available_bytes // 1024
            return total, available
        import subprocess
        for line in subprocess.run(["ps", "-axo", "rss=,comm="], capture_output=True, text=True).stdout.splitlines():
            rss, _, command = line.strip().partition(" ")
            if rss.isdigit() and os.path.basename(command.strip()) == "labctl":
                total += int(rss)
        pages = subprocess.run(["vm_stat"], capture_output=True, text=True).stdout
        size = 16384
        free = 0
        for line in pages.splitlines():
            if "page size of" in line:
                size = int(line.split("page size of")[1].split()[0])
            elif line.split(":")[0] in ("Pages free", "Pages inactive", "Pages speculative", "Pages purgeable"):
                free += int(line.split(":")[1].strip().rstrip("."))
        return total, free * size // 1024

    def run(self):
        while not self.stop.is_set():
            total, available = self._sample()
            if available is not None:
                self.min_available_kb = available if self.min_available_kb is None else min(self.min_available_kb, available)
            self.peak_rss_kb = max(self.peak_rss_kb, total)
            self.samples += 1
            self.stop.wait(self.period)


def resolve(campaign, name):
    """The design, its identity and its historical record. ``name``: a candidate id of the campaign archive, or 'box139'."""
    if name == "box139":
        design = BOX139["design"]
        cid = R.candidate_id("box", design)
        return {"name": name, "id": cid, "family": "box", "design": design, "mass_kg": 0.139104, "historical": {"archive": None, "campaign_cert": None, "recorded": BOX139_HISTORY}}
    archive = read_json(Path(campaign) / "archive.json", {})
    items = archive.get("candidates", {})
    items = items.values() if isinstance(items, dict) else items
    row = next((r for r in items if r.get("id") == name), None)
    if row is None:
        raise SystemExit(f"{name}: not in the archive of {campaign}")
    cert = None
    for path in sorted((Path(campaign) / "certs").glob(f"{name}-*.json")):
        record = read_json(path, {})
        if record.get("outcome") == "FEASIBLE" or record.get("verified"):
            cert = {"file": path.name, "outcome": record.get("outcome"), "reason": record.get("reason"), "verified": record.get("verified"),
                    "gates": {k: {kk: g.get(kk) for kk in ("status", "fine", "conservative", "optimistic", "band", "limit", "mode_status", "stress_status", "evidence_strength")}
                              for k, g in record.get("gates", {}).items()}, "seconds": record.get("seconds")}
            break
    return {"name": name, "id": name, "family": row["family"], "design": row["design"], "mass_kg": row["mass_kg"],
            "historical": {"archive": {k: row.get(k) for k in ("status", "level", "reason", "mass_kg", "disp_m", "attempted")}, "campaign_cert": cert, "recorded": None}}


def audit(args, spec, ids, base, store, budget, slots):
    path = Path(args.out) / "records" / f"{spec['id']}.json"
    done = read_json(path)
    if done and done.get("certification") and done["certification"].get("design_status"):
        print(f"{spec['id']}: record exists, not recomputed", flush=True)
        return done
    began = time.monotonic()
    record = {"name": spec["name"], "id": spec["id"], "family": spec["family"], "design_mm": spec["design"], "mass_kg": spec["mass_kg"], "historical": spec["historical"],
              "policy": LS.POLICY["name"], "policy_hash": LS.policy_hash(), "limit_Pa": LS.allowable(), "exe": args.exe, "exe_fingerprint": fingerprint_file(args.exe),
              "commit": subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip(), "started": time.strftime("%Y-%m-%d %H:%M:%S")}
    try:
        out = C.certify(args.exe, base, ids, spec["design"], Path(args.out) / "evidence" / spec["family"], spec["id"], compute=args.compute, gpu_slots=slots,
                        timeout=3 * args.solve_timeout, store=store, budget=budget, solid="always", regions=False, local="always", local_workers=args.local_workers)
        record["certification"] = out
    except Exception as err:      # a failed attempt is a record, never a silent gap
        record["certification"] = None
        record["error"] = f"{type(err).__name__}: {err}"
    record["wall_seconds"] = time.monotonic() - began
    atomic_json(path, record)
    status = (record.get("certification") or {}).get("design_status")
    print(f"{spec['id']}: {status} outcome {(record.get('certification') or {}).get('outcome')} ({record['wall_seconds']:.0f} s)", flush=True)
    return record


def share_solve_memory(processes):
    """Give every labctl child its share of one machine-wide solver memory budget; returns the share in MiB.

    Each labctl sizes its solver memory (the direct Cholesky factor first of all) from LAB_SOLVE_MEMORY_MB, or from half of the
    memory available when it starts, as if it ran alone. Here up to PROCESSES of them run at once (designs in parallel times zone
    workers): with LAB_SOLVE_MEMORY_MB=60000 each of them could size a factor for up to about 55 GiB, and on 30 Nov 2026 such a
    run reached the 20 GiB memory floor of its guard after 21 minutes. The total is the variable when it is set, else half of the memory available now; the children
    inherit the share through the environment."""
    total = float(os.environ.get("LAB_SOLVE_MEMORY_MB") or 0)
    if total <= 0:
        available_bytes = host_resources.available_memory_bytes()   # bounded by the container's cgroup (tools/host_resources.py)
        if available_bytes is not None:
            available_kib = available_bytes / 1024
        else:
            available_kib = os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 1024
        total = 0.5 * available_kib / 1024
    share = max(1, int(total / max(1, processes)))
    os.environ["LAB_SOLVE_MEMORY_MB"] = str(share)
    return share


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", required=True)
    parser.add_argument("--campaign", default="build/autodesign/campaign1")
    parser.add_argument("--designs", nargs="+", default=["box-291f30f1", "ibeam-22be8333", "ibeam-f77f7cc9", "box139"])
    parser.add_argument("--compute", default="auto", choices=("auto", "cpu", "cuda"))
    parser.add_argument("--parallel", type=int, default=2, help="designs certified concurrently")
    parser.add_argument("--local-workers", type=int, default=2, help="zone runs concurrent inside one certification")
    parser.add_argument("--gpu-slots", type=int, default=4)
    parser.add_argument("--solve-timeout", type=float, default=180)
    args = parser.parse_args()
    share = share_solve_memory(max(1, args.parallel) * max(1, args.local_workers))
    print(f"solver memory: {share} MiB for each labctl ({max(1, args.parallel)} designs x {max(1, args.local_workers)} zone workers)", flush=True)
    out = Path(args.out)
    (out / "records").mkdir(parents=True, exist_ok=True)
    specs = [resolve(args.campaign, name) for name in args.designs]
    maps = {}
    for family in sorted({s["family"] for s in specs}):
        maps[family] = bootstrap(args.exe, P.FAMILIES[family], out / "base" / family)
    store = StudyCache(out / "studies", fingerprint_file(args.exe))
    budget = B.Budget(1.0, "cpu" if args.compute == "cpu" else "cuda")
    slots = SlotTracker(args.gpu_slots)
    monitor = Monitor()
    monitor.start()
    began = time.monotonic()
    with ThreadPoolExecutor(max_workers=max(1, args.parallel)) as pool:
        futures = [pool.submit(audit, args, spec, *maps[spec["family"]], store, budget, slots) for spec in specs]
        records = [f.result() for f in futures]
    monitor.stop.set()
    summary = {"policy": LS.POLICY["name"], "policy_hash": LS.policy_hash(), "wall_seconds": time.monotonic() - began, "peak_labctl_rss_gib": monitor.peak_rss_kb / 2 ** 20,
               "min_available_memory_gib": (monitor.min_available_kb or 0) / 2 ** 20, "study_cache": store.stats, "gpu_slots": slots.limit,
               "designs": [{"id": r["id"], "design_status": (r.get("certification") or {}).get("design_status"), "outcome": (r.get("certification") or {}).get("outcome"),
                            "wall_seconds": r["wall_seconds"], "error": r.get("error")} for r in records]}
    atomic_json(out / "summary.json", summary)
    print(json.dumps(summary, indent=1, default=str))


if __name__ == "__main__":
    main()
