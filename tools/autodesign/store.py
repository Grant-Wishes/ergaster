"""Crash-safe persistence of a campaign (Phase 21). Standard library only.

A multi-hour campaign is interrupted: by the user, by a power cut, by ``kill -9``. Nothing it persists may be left half written, and nothing expensive
may be paid for twice.

  atomic_json / atomic_text   write to a temporary file in the same directory, fsync, ``os.replace``: a reader sees the old or the new file, never a prefix.
  read_json                   a missing file is ``default``; a file that does not parse is renamed ``*.corrupt`` (kept for inspection) and read as missing.
  StudyCache                  one JSON file per evidence study, keyed by everything that determines its result (code fingerprint of the ``labctl`` binary,
                              backend, design, metric, load case, refinement ladder, region). A completed study is reused; a study that ended TIMEOUT is
                              CENSORED evidence recorded with its budget and reused only for a budget that is not larger (a larger budget is new information).
  Journal                     append-only JSONL of campaign events (stage start/end, candidate decisions, cache hits), flushed per line.
"""
import hashlib
import json
import os
import threading
import time
from pathlib import Path

CACHE_VERSION = 1


def atomic_text(path, text):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f".{path.name}.tmp{os.getpid()}.{threading.get_ident()}")
    with open(tmp, "w") as handle:
        handle.write(text)
        handle.flush()
        os.fsync(handle.fileno())
    os.replace(tmp, path)


def atomic_json(path, data, **kwargs):
    atomic_text(path, json.dumps(data, indent=kwargs.pop("indent", 1), default=str, **kwargs))


def read_json(path, default=None):
    path = Path(path)
    if not path.exists():
        return default
    try:
        return json.loads(path.read_text())
    except (ValueError, OSError):
        try:
            os.replace(path, path.with_name(path.name + ".corrupt"))
        except OSError:
            pass
        return default


def fingerprint_file(path):
    """Digest of a binary: a rebuilt ``labctl`` invalidates the evidence it produced (a different solver is a different experiment)."""
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()[:16]


class StudyCache:
    """Directory of completed evidence studies. Thread-safe; counters distinguish hits, misses, censored reuse and re-attempts."""

    def __init__(self, directory, code_fingerprint="unknown", enabled=True):
        self.dir = Path(directory)
        self.code = code_fingerprint
        self.enabled = enabled
        self.lock = threading.Lock()
        self.stats = {"hits": 0, "misses": 0, "censored_reused": 0, "censored_retried": 0, "stored": 0}
        if enabled:
            self.dir.mkdir(parents=True, exist_ok=True)

    def key(self, **parts):
        text = json.dumps({"v": CACHE_VERSION, "code": self.code, **parts}, sort_keys=True, default=str)
        return hashlib.sha256(text.encode()).hexdigest()[:24]

    def _path(self, key):
        return self.dir / f"{key}.json"

    def get(self, key, budget_s=None):
        """The stored record, or None. A censored record is returned only if the requested budget does not exceed the one it was censored at."""
        if not self.enabled:
            return None
        stored = read_json(self._path(key))
        with self.lock:
            if not stored:
                self.stats["misses"] += 1
                return None
            record = stored["record"]
            if not record.get("ok") and record.get("outcome") == "TIMEOUT":
                if budget_s is not None and budget_s > stored.get("budget_s", 0) * 1.0001:
                    self.stats["censored_retried"] += 1
                    return None
                self.stats["censored_reused"] += 1
            elif not record.get("ok"):
                self.stats["misses"] += 1          # solver failures may be transient: they are retried, never replayed as evidence
                return None
            else:
                self.stats["hits"] += 1
        return dict(record, cached=True, cached_seconds=stored.get("seconds"))

    def put(self, key, record, budget_s=None, seconds=None):
        if not self.enabled:
            return
        if not record.get("ok") and record.get("outcome") != "TIMEOUT":
            return
        atomic_json(self._path(key), {"key": key, "code": self.code, "stored_at": time.time(), "budget_s": budget_s, "seconds": seconds, "record": record})
        with self.lock:
            self.stats["stored"] += 1


class Journal:
    """Append-only event log. One JSON object per line, flushed immediately, so an interrupted campaign still explains what it was doing."""

    def __init__(self, path):
        self.path = Path(path)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.lock = threading.Lock()

    def add(self, event, **fields):
        line = json.dumps({"t": time.time(), "event": event, **fields}, separators=(",", ":"), default=str)
        with self.lock, open(self.path, "a") as handle:
            handle.write(line + "\n")
            handle.flush()

    def events(self):
        if not self.path.exists():
            return []
        out = []
        for line in self.path.read_text().splitlines():
            try:
                out.append(json.loads(line))
            except ValueError:
                pass            # a final line cut by a kill is dropped, never fatal
        return out
