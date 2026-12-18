"""Typed client for the Ergaster Engineering API v2 (JSON-RPC over `labctl serve --stdio`).

Standard library only, like the rest of tools/. One ``LabHost`` owns one `labctl`
process (one project directory, one writer lock). A host admits a fixed number of sessions
for its whole lifetime (default 8) and a session a fixed number of experiments (default 8) and
512 calls, so callers that need more work recycle hosts (``farm.py``) or ask the host for more:
``LabHost(..., max_sessions=32, max_experiments=24, results_memory_mb=4096)`` (Phase 24D-E: the
limits of a host are configurable, up to 64 each, and the memory held by results is accounted;
``host.data("host.resources")`` says what is held). The module constants are the defaults.
"""
from contextlib import nullcontext
import atexit
import json
import os
import select
import subprocess
import tempfile
import threading
import time

API_VERSION = 2
MAX_SESSIONS_PER_HOST = 8
MAX_EXPERIMENTS_PER_SESSION = 8
MAX_CALLS_PER_SESSION = 512
_LIVE = set()


@atexit.register
def _reap():
    for proc in list(_LIVE):
        try:
            proc.kill()
        except Exception:
            pass


def kill_all():
    """Kill every host this process started: an interrupted campaign must not leave solves running (or wait for them) on its way out."""
    for proc in list(_LIVE):
        try:
            proc.kill()
        except Exception:
            pass


def failure_outcome(code):
    """Numerical/session failure is never a physical constraint violation."""
    if code in ("TIMEOUT", "CANCELLED"):   # CANCELLED: the cooperative per-call deadline (timeout_s) fired inside the solver
        return "TIMEOUT"
    if code in ("INVALID", "REFERENCE_MISSING", "REFERENCE_AMBIGUOUS"):
        return "MODEL_INVALID"
    return "SOLVER_FAILED"


class LabError(Exception):
    """Structured Engineering API failure (never a parsed log line)."""

    def __init__(self, message, code="", tool="", data=None):
        super().__init__(f"{tool + ': ' if tool else ''}{message}")
        self.message, self.code, self.tool, self.data = message, code, tool, data or {}


class LabHost:
    """A running `labctl serve --stdio` process plus its current session."""

    def __init__(self, exe, project, name="host", request_timeout=120.0, compute="auto", solve_timeout=180.0, gpu_slots=None, deadline=None, max_sessions=None, max_experiments=None, results_memory_mb=None):
        self.exe, self.project, self.name = exe, str(project), name
        if compute not in ("auto", "cpu", "cuda") or solve_timeout <= 0:
            raise ValueError("valid compute backend and positive solve timeout required")
        self.compute, self.solve_timeout, self.gpu_slots = compute, solve_timeout, gpu_slots
        self.request_timeout = request_timeout
        self.deadline = deadline
        self._stderr = tempfile.TemporaryFile()       # kept so that a dead host is reported with its own reason
        self.max_sessions = max_sessions or MAX_SESSIONS_PER_HOST
        self.max_experiments = max_experiments or MAX_EXPERIMENTS_PER_SESSION
        flags = []
        if max_sessions:
            flags += ["--max-sessions", str(int(max_sessions))]
        if max_experiments:
            flags += ["--max-experiments", str(int(max_experiments))]
        if results_memory_mb:
            flags += ["--results-memory-mb", str(float(results_memory_mb))]
        self.proc = subprocess.Popen(
            [self.exe, "serve", "--load", self.project, "--stdio", *flags],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self._stderr, bufsize=0)
        _LIVE.add(self.proc)
        self._fd = self.proc.stdout.fileno()
        self._buffer = b""
        self._id = 0
        self._lock = threading.Lock()
        self.token = None
        self.sessions_opened = 0
        self.session_calls = 0
        self.session_experiments = 0
        self.total_calls = 0
        self.total_experiments = 0
        self.busy_seconds = 0.0
        self.audits = []          # exported observable-action audits of closed sessions

    # ---- raw protocol -------------------------------------------------------------
    def _readline(self, timeout):
        deadline = time.monotonic() + timeout
        while b"\n" not in self._buffer:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                self.kill()
                raise LabError(f"no reply within {timeout:.0f}s; host killed", "TIMEOUT")
            ready, _, _ = select.select([self._fd], [], [], remaining)
            if not ready:
                continue
            chunk = os.read(self._fd, 1 << 20)
            if not chunk:
                raise LabError(self._death(), "HOST_DEAD")
            self._buffer += chunk
        line, _, self._buffer = self._buffer.partition(b"\n")
        return line

    def _death(self):
        """Why the host is gone: exit status or signal and the tail of its stderr (e.g. PROJECT_BUSY)."""
        try:
            code = self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            code = None
        try:
            self._stderr.seek(0)
            tail = self._stderr.read()[-300:].decode(errors="replace").strip().replace("\n", " | ")
        except (OSError, ValueError):
            tail = ""
        how = "still running" if code is None else (f"signal {-code}" if code < 0 else f"exit {code}")
        return f"host terminated ({how}{': ' + tail if tail else ''})"

    def rpc(self, method, _wait=None, **params):
        """_wait is the client-side reply timeout; `timeout` (a session field) belongs to ``params``."""
        with self._lock:
            allowed = _wait or self.request_timeout
            if self.deadline is not None:
                allowed = min(allowed, self.deadline - time.monotonic())
                if allowed <= 0:
                    self.kill()
                    raise LabError("campaign wall-clock budget reached; host killed", "TIMEOUT", method)
            self._id += 1
            request = {"jsonrpc": "2.0", "id": self._id, "method": method,
                       "params": {"api_version": API_VERSION, **params}}
            t0 = time.perf_counter()
            try:
                self.proc.stdin.write(json.dumps(request, separators=(",", ":")).encode() + b"\n")
            except (BrokenPipeError, ValueError):
                raise LabError(self._death(), "HOST_DEAD", method)
            line = self._readline(allowed)
            self.busy_seconds += time.perf_counter() - t0
        reply = json.loads(line)
        if "error" in reply:
            err = reply["error"]
            data = err.get("data", {})
            raise LabError(err.get("message", ""), data.get("code", ""), method, data)
        return reply["result"]

    # ---- sessions -----------------------------------------------------------------
    @property
    def sessions_left(self):
        return self.max_sessions - self.sessions_opened

    def open_session(self, goal, permissions=63, timeout=3600):
        if self.token:
            self.close_session()
        if self.sessions_left <= 0:
            raise LabError("host session allowance exhausted; restart host", "HOST_FULL")
        result = self.rpc("session.create", goal=goal[:200], permissions=permissions,
                          max_calls=MAX_CALLS_PER_SESSION, max_experiments=self.max_experiments,
                          timeout=timeout)
        self.token = result["session"]
        self.sessions_opened += 1
        self.session_calls = 0
        self.session_experiments = 0
        self.call("compute.backend.set", compute=self.compute)
        return result

    def export_audit(self):
        """Observable-action audit (never hidden reasoning), paged through session.audit."""
        entries, total = [], None
        while total is None or len(entries) < total:
            page = self.call("session.audit", offset=len(entries), limit=64, _count=False)["data"]
            total = page["total"]
            entries.extend(page["items"])
            if not page["items"]:
                break
        return entries

    def close_session(self, keep_audit=True):
        if not self.token:
            return
        try:
            if keep_audit:
                self.audits.append(self.export_audit())
            self.call("session.cancel", _count=False)
        except LabError:
            pass   # an applied, rejected or ended session is finished: cancel is refused (INVALID_SESSION_STATE) and its recorded outcome stays
        self.token = None

    # ---- tools --------------------------------------------------------------------
    def call(self, tool, expected_revision=None, _count=True, _timeout=None, **arguments):
        """Invoke one registry tool. Returns the full result object (revision, data, result_id...)."""
        params = {"session": self.token, "name": tool, "arguments": arguments}
        if expected_revision is not None:
            params["expected_revision"] = str(expected_revision)
        if _count:
            self.session_calls += 1
            self.total_calls += 1
        return self.rpc("tools.call", _wait=_timeout, **params)

    def data(self, tool, **arguments):
        return self.call(tool, **arguments)["data"]

    def solve(self, study, timeout=None, light=False, **extra):
        """structural.solve consumes one experiment of the session budget."""
        self.session_experiments += 1
        self.total_experiments += 1
        gate = self.gpu_slots if self.gpu_slots is not None and self.compute != "cpu" and (not light or self.compute == "cuda") else nullcontext()
        limit = min(timeout or self.solve_timeout, self.solve_timeout)
        if self.deadline is not None:
            limit = min(limit, self.deadline - time.monotonic())
        # The solver polls this deadline between iterations and returns CANCELLED cleanly: the host survives and
        # the failure is reported as a timeout with the time actually spent. The hard client timeout is only a backstop.
        extra.setdefault("timeout_s", max(1.0, limit - 2.0))
        with gate:
            return self.call("structural.solve", _timeout=limit + 15.0, id=str(study), **extra)["data"]

    # ---- lifecycle ----------------------------------------------------------------
    @property
    def alive(self):
        return self.proc.poll() is None

    def kill(self):
        try:
            self.proc.kill()
        except Exception:
            pass

    def close(self):
        try:
            if self.token and self.alive:
                self.close_session()
        except Exception:
            pass
        finally:
            try:
                self.proc.stdin.close()
            except Exception:
                pass
            try:
                self.proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
            _LIVE.discard(self.proc)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()
