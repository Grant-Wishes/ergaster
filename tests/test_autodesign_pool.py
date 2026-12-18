"""The evaluation farm and the host pool under stress, on the real Engineering API (bounded: a few minutes).

    python3 tests/test_autodesign_pool.py [build/cuda/labctl]

  recycling      a host admits 8 sessions of 8 experiments: 60 shell evaluations (static pair + modal = 3 experiments each) on 3 workers force many fresh sessions
                 and several host restarts, with no failure
  crash          a worker's `labctl` is killed (SIGKILL) while the batch runs: the farm restarts the host, retries, and returns every result
  cancellation   a study with a timeout shorter than its cost ends TIMEOUT (censored, not a solver failure), the next study on the same machine still runs
  slots          six workers on two device slots: the number of slots held at once never exceeds two, nobody starves (every task completes)
  cleanup        after close() no `labctl serve` of this directory is alive, and no evaluation failed because a project was busy
"""
import os
import shutil
import signal
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import evidence                       # noqa: E402
import problem as P                   # noqa: E402
from bootstrap import bootstrap       # noqa: E402
from farm import Farm                 # noqa: E402
from sched import SlotTracker, labctl_processes   # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/cuda/labctl")


def designs(n, family):
    out = []
    for i in range(n):
        out.append({"W": 30 + (i % 7) * 2.5, "H": 32 + (i % 5) * 3.0, "tw": 2.0 + (i % 4) * 0.4, "tf": 2.0 + (i % 3) * 0.5} if family == "box" else
                   {"bf": 25 + (i % 7) * 3.0, "H": 32 + (i % 5) * 3.0, "tw": 2.0 + (i % 4) * 0.4, "tf": 2.0 + (i % 3) * 0.5})
    return out


def main():
    root = Path(tempfile.mkdtemp(prefix="pool-", dir=ROOT / "tmp"))
    try:
        ids, base = bootstrap(exe, P.FAMILIES["box"], root / "projects")
        # ---- recycling + crash: 60 shell evaluations on 3 workers, one worker killed while it runs
        farm = Farm(exe, P.FAMILIES["box"], ids, base, root / "work", workers=3, ledger=root / "ledger.jsonl", compute="cpu", gpu_slots=SlotTracker(2), solve_timeout=120)
        batch = designs(60, "box")
        killed = []

        def assassin():
            time.sleep(1.5)
            for pid in labctl_processes(str(root / "work")):
                os.kill(pid, signal.SIGKILL)
                killed.append(pid)
                break
        threading.Thread(target=assassin, daemon=True).start()
        records = farm.evaluate_many(batch, "F2", modal=True)
        stats = dict(farm.stats)
        assert all(r["ok"] for r in records), [r for r in records if not r["ok"]][:2]
        assert killed, "the crash test did not find a host to kill"
        assert stats["host_restarts"] >= 4, stats               # 3 initial hosts + the killed one (+ the session allowance of the long-lived ones)
        assert stats["failures"] == 0, stats
        again = farm.evaluate_many(batch, "F2", modal=True)
        assert farm.stats["cache_hits"] >= 60 and all(a["metrics"]["mass_kg"] == b["metrics"]["mass_kg"] for a, b in zip(records, again)), "repeats are served by the cache"
        farm.close()
        assert labctl_processes(str(root / "work")) == [], "no host survives close()"
        # ---- cancellation: a buckling ladder with a 6 s allowance is cut by the cooperative deadline and reported as TIMEOUT
        began = time.monotonic()
        cut = evidence.run_study(exe, base, ids, dict(W=25, H=51.4, tw=1.4, tf=1.4), "buckling", root / "evidence", "cut", levels=4, initial=0.01, timeout=6, compute="cpu", idealization=2)
        assert not cut["ok"] and cut["outcome"] == "TIMEOUT" and time.monotonic() - began < 60, cut.get("error")
        fast = evidence.run_study(exe, base, ids, dict(W=40, H=30, tw=3, tf=3), "section_displacement", root / "evidence", "fast", levels=3, initial=0.02, timeout=240, compute="cpu",
                                  idealization=2, region=([0.25 - 1e-6, -1, -1], [0.25 + 1e-6, 1, 1]), axis=2)
        assert fast["ok"], fast.get("error")
        assert labctl_processes(str(root / "evidence")) == []
        # ---- slots: six workers, two slots, device shells (only meaningful when a device is present)
        tracker = SlotTracker(2)
        ids2, base2 = bootstrap(exe, P.FAMILIES["ibeam"], root / "projects2")
        farm2 = Farm(exe, P.FAMILIES["ibeam"], ids2, base2, root / "work2", workers=6, compute="auto", gpu_slots=tracker, solve_timeout=240)
        recs = farm2.evaluate_many(designs(24, "ibeam"), "F2", modal=True)
        report = tracker.report()
        farm2.close()
        assert all(r["ok"] for r in recs), [r.get("error") for r in recs if not r["ok"]][:3]
        assert report["limit_respected"] and report["max_concurrent"] <= 2 and report["currently_held"] == 0, report
        assert farm2.stats["failures"] == 0 and farm2.stats["solves_requested"] == 24
        assert labctl_processes(str(root)) == []
        print(f"PASS pool: recycling ({stats['host_restarts']} host starts, {stats['sessions']} sessions for 60 evaluations), crash recovered (killed {killed}), "
              f"censored timeout, slots max {report['max_concurrent']}/2 (acquisitions {report['acquisitions']}, max wait {report['wait_max_s']:.1f}s), no process left")
    finally:
        shutil.rmtree(root, ignore_errors=True)


main()
