"""Resource accounting of a campaign (Phase 21). Standard library only.

``SlotTracker`` is the GPU-slot semaphore of Phase 19/20 with measurements: how many slots were ever held at once (must never exceed the limit), how long
callers waited, how long slots were held. ``labctl_processes`` finds the host processes of a campaign by their command line so that a finished campaign can
prove it left none behind.
"""
import os
import threading
import time


class SlotTracker:
    """A bounded semaphore usable as a context manager (the interface LabHost and the evidence runner use) that records its own utilisation."""

    def __init__(self, limit):
        if limit < 1:
            raise ValueError("at least one slot")
        self.limit = limit
        self._sem = threading.BoundedSemaphore(limit)
        self._lock = threading.Lock()
        self._local = threading.local()
        self.active = self.max_active = self.acquired = 0
        self.wait_total = self.wait_max = self.hold_total = 0.0
        self.started = time.monotonic()

    def __enter__(self):
        t0 = time.monotonic()
        self._sem.acquire()
        now = time.monotonic()
        with self._lock:
            self.active += 1
            self.acquired += 1
            self.max_active = max(self.max_active, self.active)
            wait = now - t0
            self.wait_total += wait
            self.wait_max = max(self.wait_max, wait)
        stack = getattr(self._local, "stack", None)
        if stack is None:
            stack = self._local.stack = []
        stack.append(now)
        return self

    def __exit__(self, *exc):
        held = time.monotonic() - self._local.stack.pop()
        with self._lock:
            self.active -= 1
            self.hold_total += held
        self._sem.release()
        return False

    def acquire(self, *a, **k):          # semaphore-compatible entry points for callers that do not use ``with``
        self.__enter__()
        return True

    def release(self):
        self.__exit__()

    def report(self):
        wall = max(time.monotonic() - self.started, 1e-9)
        with self._lock:
            return {"limit": self.limit, "max_concurrent": self.max_active, "acquisitions": self.acquired, "wait_total_s": self.wait_total,
                    "wait_max_s": self.wait_max, "hold_total_s": self.hold_total, "utilisation": self.hold_total / (wall * self.limit),
                    "limit_respected": self.max_active <= self.limit, "currently_held": self.active}


def _process_table():
    """(pid, command line) of every process: /proc on Linux, `ps` elsewhere (macOS has no /proc)."""
    rows = []
    if os.path.isdir("/proc/self"):
        for entry in os.listdir("/proc"):
            if not entry.isdigit():
                continue
            try:
                with open(f"/proc/{entry}/cmdline", "rb") as handle:
                    parts = handle.read().split(b"\0")
            except OSError:
                continue
            rows.append((int(entry), b" ".join(parts).decode(errors="replace")))
        return rows
    import subprocess
    listing = subprocess.run(["ps", "-axo", "pid=,command="], capture_output=True, text=True).stdout
    for line in listing.splitlines():
        pid, _, command = line.strip().partition(" ")
        if pid.isdigit():
            rows.append((int(pid), command.strip()))
    return rows


def labctl_processes(marker):
    """PIDs of live ``labctl`` processes whose command line contains ``marker`` (a path under the campaign directory)."""
    return [pid for pid, text in _process_table() if "labctl" in text and " serve" in text and marker in text and pid != os.getpid()]
