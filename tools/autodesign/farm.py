"""Parallel evaluation farm: a pool of Ergaster hosts driven through the Engineering API.

Every worker thread owns one `labctl serve` process on a private copy of the base project
(the OS writer lock admits one host per project path). A host admits 8 sessions of 8
experiments, so a worker transparently restarts its process when the allowance is used up
or the process dies/hangs, then retries the task. Results are cached and appended to a
JSONL ledger, which also makes a campaign resumable.
"""
import json
import queue
import shutil
import threading
import time
from pathlib import Path

from labclient import LabHost, LabError, failure_outcome
from evaluator import Evaluator, HostExhausted
import problem as P


def design_key(family, design, level, modal, compute="auto"):
    parts = ",".join(f"{n}={P.fmt_mm(design[n])}" for n in sorted(design))
    mode = "B" if modal == "buckling" else "M" if modal else "S"
    return f"solver4-idealization|{compute}|{family}|{level}|{mode}|{parts}"


class Farm:
    def __init__(self, exe, family, idmap, base_project, workdir, workers=8, ledger=None, log=None, compute="auto", gpu_slots=None, solve_timeout=180):
        self.exe, self.family, self.ids = exe, family, idmap
        self.base, self.workdir = Path(base_project), Path(workdir)
        self.workdir.mkdir(parents=True, exist_ok=True)
        self.n = workers
        self.compute, self.solve_timeout = compute, solve_timeout
        self.gpu_slots = gpu_slots if gpu_slots is not None else threading.BoundedSemaphore(4)
        self.log = log or (lambda *a: None)
        self.cache, self.lock = {}, threading.Lock()
        self.ledger_path = Path(ledger) if ledger else None
        self.stats = {"solves_requested": 0, "cache_hits": 0, "host_restarts": 0, "failures": 0,
                      "solver_seconds": 0.0, "wall_seconds": 0.0, "api_calls": 0, "sessions": 0}
        if self.ledger_path and self.ledger_path.exists():
            for line in self.ledger_path.read_text().splitlines():
                try:
                    rec = json.loads(line)
                    if rec["family"] == family.key and rec.get("ok"):      # failures may be transient: retry them
                        self.cache[rec["key"]] = rec
                except (ValueError, KeyError):
                    pass
        self._queue, self._threads, self._started = queue.Queue(), [], False
        self._retired = []

    # ---- worker -------------------------------------------------------------------
    def _project_for(self, index):
        path = self.workdir / f"{self.family.key}-w{index}.lab"
        if not path.exists():
            shutil.copytree(self.base, path)
        return path

    def _start_host(self, index):
        host = LabHost(self.exe, self._project_for(index), f"{self.family.key}-w{index}", compute=self.compute, solve_timeout=self.solve_timeout, gpu_slots=self.gpu_slots)
        return host, Evaluator(host, self.ids)

    def _worker(self, index):
        host = evaluator = None
        while True:
            task = self._queue.get()
            if task is None:
                break
            slot, design, level, modal, done = task
            record = None
            for attempt in range(3):
                try:
                    if host is None or not host.alive:
                        host, evaluator = self._start_host(index)
                        with self.lock:
                            self.stats["host_restarts"] += 1
                    metrics = evaluator.evaluate(design, level, modal)
                    record = {"ok": True, "outcome": "UNVERIFIED", "metrics": metrics}
                    break
                except HostExhausted:
                    self._retire(host)
                    host = None
                except LabError as err:
                    if err.code in ("HOST_DEAD", "TIMEOUT"):
                        self._retire(host)
                        host = None
                        record = {"ok": False, "error": err.code, "message": err.message[:200]}
                        if err.code == "TIMEOUT":
                            break           # a solve that hangs once will hang again: report, do not retry
                        continue
                    record = {"ok": False, "error": err.code or "API_ERROR", "message": err.message[:200]}
                    if host and host.alive:
                        # A failed edit may leave the draft inconsistent: start from a clean session.
                        try:
                            evaluator._fresh_session()
                        except HostExhausted:
                            self._retire(host)
                            host = None
                    break
                except Exception as err:
                    # Never strand the coordinator's semaphore after a client
                    # or serialization error. This is not a physical outcome.
                    record = {"ok": False, "error": "CLIENT_ERROR", "message": str(err)[:200]}
                    self._retire(host)
                    host = None
                    break
            if record is None:
                record = {"ok": False, "error": "RETRIES_EXHAUSTED", "message": "host kept failing"}
            if not record["ok"]:
                record["outcome"] = failure_outcome(record.get("error"))
            slot["record"] = record
            done.release()
        self._retire(host)

    def summary(self):
        """Counters including hosts still alive (call after close() for final totals)."""
        return dict(self.stats)

    def _retire(self, host):
        if host is None:
            return
        with self.lock:
            self.stats["api_calls"] += host.total_calls
            self.stats["sessions"] += host.sessions_opened
            self.stats["solver_seconds"] += host.busy_seconds
        try:
            host.close()
        except Exception:
            pass

    def _ensure_threads(self):
        if self._started:
            return
        self._started = True
        for i in range(self.n):
            t = threading.Thread(target=self._worker, args=(i,), daemon=True)
            t.start()
            self._threads.append(t)

    # ---- API ----------------------------------------------------------------------
    def evaluate_many(self, designs, level, modal=False, progress=None):
        """Evaluate designs (dict name->mm) in parallel. Returns one record per design."""
        self._ensure_threads()
        t0 = time.perf_counter()
        results = [None] * len(designs)
        pending = []
        done = threading.Semaphore(0)
        for i, d in enumerate(designs):
            key = design_key(self.family.key, d, level, modal, self.compute)
            with self.lock:
                self.stats["solves_requested"] += 1
                cached = self.cache.get(key)
            if cached is not None:
                results[i] = cached
                with self.lock:
                    self.stats["cache_hits"] += 1
                continue
            slot = {"key": key, "design": d}
            pending.append((i, slot))
            self._queue.put((slot, d, level, modal, done))
        for count, (i, slot) in enumerate(pending, 1):
            done.acquire()
        for i, slot in pending:
            rec = dict(slot["record"])
            rec.update(key=slot["key"], family=self.family.key, level=level, modal=modal,
                       design={n: slot["design"][n] for n in sorted(slot["design"])})
            results[i] = rec
            with self.lock:
                if rec["ok"]:
                    self.cache[rec["key"]] = rec
                else:
                    self.stats["failures"] += 1
                if self.ledger_path:
                    with self.ledger_path.open("a") as f:
                        f.write(json.dumps(rec, separators=(",", ":")) + "\n")
        self.stats["wall_seconds"] += time.perf_counter() - t0
        if progress:
            progress(len(designs))
        return results

    def close(self):
        for _ in self._threads:
            self._queue.put(None)
        for t in self._threads:
            t.join(timeout=30)
        self._threads, self._started = [], False
