"""The memory and processors this process may really use (the Python side of lab_cgroup_memory_headroom and lab_available_cpus, src/platform/posix.c).

Inside a container the host's figures lie: on a RunPod pod (3 Dec 2026) /proc/meminfo said 430 GiB available and os.cpu_count() 96, while the
container's cgroup allowed 46.6 GiB and 7.65 CPUs. Sizing lanes, make -j and solve budgets from the host figures oversubscribes the CPUs and lets
solves grow until the kernel kills them. Standard library only."""
import math
import os
from pathlib import Path


def _read(path):
    try:
        return Path(path).read_text().strip()
    except OSError:
        return None


def _cgroup2_dirs():
    """The cgroup v2 directory of this process and its ancestors up to /sys/fs/cgroup (empty on a v1-only host)."""
    text = _read('/proc/self/cgroup') or ''
    line = next((l[3:] for l in text.splitlines() if l.startswith('0::')), None)
    if line is None:
        return []
    d = Path('/sys/fs/cgroup' + ('' if line == '/' else line))
    out = [d]
    while d != Path('/sys/fs/cgroup') and str(d).startswith('/sys/fs/cgroup'):
        d = d.parent
        out.append(d)
    return out


def _stat(path, key):
    for line in (_read(path) or '').splitlines():
        name, _, value = line.partition(' ')
        if name == key:
            return float(value)
    return 0.0


def cgroup_memory_headroom():
    """Bytes the tightest memory cgroup of this process still allows (inactive file cache counted as free), or None when no limit applies."""
    best = None
    for d in _cgroup2_dirs():
        limit = _read(d / 'memory.max')
        if limit and limit != 'max':
            room = float(limit) - float(_read(d / 'memory.current') or 0) + _stat(d / 'memory.stat', 'inactive_file')
            best = max(0.0, room) if best is None else min(best, max(0.0, room))
    limit = _read('/sys/fs/cgroup/memory/memory.limit_in_bytes')
    if limit and 0 < float(limit) < 1e18:
        room = float(limit) - float(_read('/sys/fs/cgroup/memory/memory.usage_in_bytes') or 0) + _stat('/sys/fs/cgroup/memory/memory.stat', 'total_inactive_file')
        best = max(0.0, room) if best is None else min(best, max(0.0, room))
    return best


def meminfo_available():
    """MemAvailable in bytes, or None off Linux."""
    for line in (_read('/proc/meminfo') or '').splitlines():
        if line.startswith('MemAvailable:'):
            return int(line.split()[1]) * 1024
    return None


def available_memory_bytes():
    """MemAvailable bounded by the cgroup headroom; None off Linux (the callers keep their own macOS paths)."""
    available = meminfo_available()
    if available is None:
        return None
    room = cgroup_memory_headroom()
    return int(min(available, room)) if room is not None else available


def available_cpus():
    """Processors of the affinity mask, capped by the cgroup CPU quota and rounded up; at least 1."""
    cpus = float(os.cpu_count() or 1)
    if hasattr(os, 'sched_getaffinity'):
        cpus = min(cpus, float(len(os.sched_getaffinity(0))))
    for d in _cgroup2_dirs():
        quota = _read(d / 'cpu.max')
        if quota and not quota.startswith('max'):
            q, p = (float(x) for x in quota.split()[:2])
            if q > 0 and p > 0:
                cpus = min(cpus, q / p)
    q, p = _read('/sys/fs/cgroup/cpu/cpu.cfs_quota_us'), _read('/sys/fs/cgroup/cpu/cpu.cfs_period_us')
    if q and p and float(q) > 0 and float(p) > 0:
        cpus = min(cpus, float(q) / float(p))
    return max(1, math.ceil(cpus))
