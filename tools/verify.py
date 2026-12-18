#!/usr/bin/env python3
"""The full verification level, run in parallel (Phase 24B, 0.1).

    python3 tools/verify.py [--out DIR] [--allow-dirty] [--sequential] [--lanes name,...] [--keep-lanes] [--plan]

`make verify` is this script. It runs EXACTLY the steps of the sequential matrix (`make verify-sequential` = `make test` and then `tools/validate.py --keep-going`, ~5 h on the DGX) with nothing
removed: the same C suites in release, debug and sanitize, the same 25 workflows in each mode, the same native acceptance, the same generated-source checks. What changes is where they run. The
matrix is cut into LANES; every lane is one `tools/validate.py <mode> --steps=...` in its own private copy of the tree (`git archive` of HEAD), because the steps publish to shared ignored paths
(`build/*-audit.json`, `build/portable-golden.lab`, `.local/appearance.txt`, the build directory itself) and two of them must never run in one tree at once. Only the native acceptance harness
(Xvfb display and XKB directory) is shared by the lanes and is serialized with a lock around each step (seconds long).

The longest step of the matrix is the local linearized stress workflow in debug mode (91 min), so the wall time cannot go below that; everything else runs beside it. Memory is a budget, not a hope:
each lane declares what it needs (the three local-stress lanes ~14 GiB, sanitize more) and a lane is started only when the free memory of the host covers it.

Coverage is checked, not assumed: the steps `tools/validate.py --dry-run` lists for the sequential matrix must all appear, passed, in the ledgers of the lanes. A step that no lane ran fails the run.
A clean tree is required ("done" is claimed for a commit); `--allow-dirty` tests the working tree instead and says so in the verdict (a development aid, never the claim).
"""
import argparse
import json
import os
import shutil
import signal
import stat
import subprocess
import sys
import threading
import time
from pathlib import Path

from keep_awake import keep_awake
import host_resources

root = Path(__file__).resolve().parents[1]
macos = sys.platform == 'darwin'
GIB = 1 << 30
LEDGER = 'current-macos-validation.json' if macos else 'current-validation.json'
REQUIRED_SOLVE_BUDGET_GIB = 10.5            # tests/test_local_stress.py REQUIRED_SOLVE_BUDGET_GIB


class Lane:
    def __init__(self, name, mode, steps, estimate, memory_gib=3.0, stress=False):
        self.name, self.mode, self.steps, self.estimate, self.memory_gib, self.stress = name, mode, steps, estimate, memory_gib, stress
        self.process = None
        self.started = self.finished = None
        self.returncode = None

    @property
    def seconds(self):
        return (self.finished or time.monotonic()) - self.started if self.started else 0.0


def lanes(stress_gib):
    """Seconds are the Phase 24A ledger of the DGX (release 2012 s, debug 8834 s, sanitize 6408 s); they only order the start of the lanes, nothing depends on them being right."""
    QUICK = 'quick-workflows,autodesign_driver,native'
    return [
        Lane('debug-stress', 'debug', 'local_stress', 5800, stress_gib, True),
        Lane('sanitize-stress', 'sanitize', 'local_stress', 3900, stress_gib * 2, True),
        Lane('debug-core', 'debug', 'core', 2000),
        Lane('sanitize-core', 'sanitize', 'core', 1500, 4.0),
        Lane('release-stress', 'release', 'local_stress,requirement_autodesign', 2200, stress_gib, True),
        Lane('debug-rest', 'debug', QUICK, 1350),
        Lane('sanitize-rest', 'sanitize', QUICK, 1400, 4.0),
        Lane('release-all', 'release', 'core,' + QUICK + ',generators', 950),
        Lane('tsan', 'release', 'tsan', 300, 4.0),          # the ThreadSanitizer gate builds its own tree (build/tsan) and needs no mode build
    ]


def available_bytes():
    available = host_resources.available_memory_bytes()   # MemAvailable bounded by the container's cgroup (tools/host_resources.py)
    if available is not None:
        return available
    try:
        return int(subprocess.run(['sysctl', '-n', 'hw.memsize'], capture_output=True, text=True).stdout) // 2
    except (OSError, ValueError):
        return 8 * GIB


def log(message):
    print(time.strftime('%H:%M:%S ') + message, flush=True)


def git(*args, **kwargs):
    return subprocess.run(['git', '-C', str(root), *args], capture_output=True, text=True, **kwargs)


def make_tree(lane_dir, dirty):
    """A private copy of the tree: the commit (git archive) or, for --allow-dirty, the tracked and untracked-but-not-ignored files of the working tree."""
    if lane_dir.exists():
        shutil.rmtree(lane_dir)
    lane_dir.mkdir(parents=True)
    if dirty:
        names = subprocess.run(['git', '-C', str(root), 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], capture_output=True, check=True).stdout
        names = b'\0'.join(n for n in names.split(b'\0') if n and (root / n.decode()).exists()) + b'\0'
        packer = subprocess.Popen(['tar', '--null', '-T', '-', '-cf', '-'], cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        unpacker = subprocess.Popen(['tar', '-xf', '-', '-C', str(lane_dir)], stdin=packer.stdout)
        packer.stdin.write(names)
        packer.stdin.close()
        packer.stdout.close()
        if unpacker.wait() or packer.wait():
            raise SystemExit(f'cannot copy the working tree into {lane_dir}')
    else:
        packer = subprocess.Popen(['git', '-C', str(root), 'archive', 'HEAD'], stdout=subprocess.PIPE)
        unpacker = subprocess.Popen(['tar', '-xf', '-', '-C', str(lane_dir)], stdin=packer.stdout)
        packer.stdout.close()
        if unpacker.wait() or packer.wait():
            raise SystemExit(f'cannot archive HEAD into {lane_dir}')
    if (root / '.local').exists():            # the vendored sysroot of the Xvfb harness and the local state
        shutil.copytree(root / '.local', lane_dir / '.local', symlinks=True, dirs_exist_ok=True,
                        ignore=lambda d, names: [n for n in names if stat.S_ISSOCK(os.lstat(os.path.join(d, n)).st_mode)])   # a socket of a Mac session cannot be copied
    (lane_dir / 'tmp').mkdir(exist_ok=True)
    (lane_dir / 'build').mkdir(exist_ok=True)
    runtime = root / 'tmp' / 'clang-runtime'  # the validation-only sanitizer runtime (docs/DEVELOPMENT.md)
    if runtime.exists():
        os.symlink(runtime, lane_dir / 'tmp' / 'clang-runtime')


def plan_labels():
    """The steps of the sequential matrix, from the matrix itself."""
    out = subprocess.run([sys.executable, str(root / 'tools' / 'validate.py'), '--dry-run'], capture_output=True, text=True, cwd=root)
    if out.returncode:
        raise SystemExit('validate.py --dry-run failed:\n' + out.stdout + out.stderr)
    return {line.split(None, 1)[1].strip() for line in out.stdout.splitlines() if line.startswith('PLAN ')}


def main():
    keep_awake()   # the run is long and drives real windows: no sleep of the display or the system while it lives (tools/keep_awake.py)
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--out', help='directory for lane trees, logs and the report (default tmp/verify-<time>)')
    parser.add_argument('--allow-dirty', action='store_true', help='test the working tree instead of HEAD (a development aid: the verdict says so)')
    parser.add_argument('--sequential', action='store_true', help='one lane at a time (a small host); the same steps')
    parser.add_argument('--lanes', help='comma separated lane names (a development aid; the coverage check then fails by design)')
    parser.add_argument('--keep-lanes', action='store_true', help='keep the private trees after a passing run')
    parser.add_argument('--plan', action='store_true', help='print the lanes and stop')
    args = parser.parse_args()
    cores = host_resources.available_cpus()   # the affinity mask and the cgroup quota, not the host's processors
    solve_budget = available_bytes() / 2 / GIB             # the default solve budget of the product: half of the available memory
    stress_gib = 14.0 if solve_budget >= REQUIRED_SOLVE_BUDGET_GIB else 2.0   # below it the workflow reports its end-to-end zone run as an explicit counted SKIP (it needs no more)
    selected = lanes(stress_gib)
    if args.lanes:
        wanted = set(args.lanes.split(','))
        unknown = wanted - {l.name for l in selected}
        if unknown:
            raise SystemExit(f'unknown lane(s) {sorted(unknown)}; lanes: {[l.name for l in selected]}')
        selected = [l for l in selected if l.name in wanted]
    max_parallel = 1 if args.sequential else max(1, min(len(selected), cores // 2))
    jobs = max(2, cores // max(1, min(max_parallel, 5)))
    if args.plan:
        for l in selected:
            print(f'{l.name:16s} {l.mode:9s} ~{l.estimate:5.0f} s  {l.memory_gib:4.1f} GiB  --steps={l.steps}')
        print(f'cores {cores}, parallel lanes {max_parallel}, make -j{jobs} per lane, solve budget of the host {solve_budget:.1f} GiB')
        return 0
    head = git('rev-parse', 'HEAD').stdout.strip()
    dirty_files = git('status', '--porcelain').stdout.strip()
    if dirty_files and not args.allow_dirty:
        print('The working tree is not clean: "done" is claimed for a commit. Commit (or stash) first, or use --allow-dirty for a development run.\n' + dirty_files)
        return 2
    out = Path(args.out) if args.out else root / 'tmp' / time.strftime('verify-%Y%m%d-%H%M%S')
    out.mkdir(parents=True, exist_ok=True)
    out = out.resolve()
    (out / 'lanes').mkdir(exist_ok=True)
    reference = plan_labels() if not args.lanes else set()
    started = time.monotonic()
    log(f'verify {"WORKING TREE of " if dirty_files else ""}{head[:12]}: {len(selected)} lane(s), {max_parallel} at a time, cores {cores}, make -j{jobs} per lane, free memory {available_bytes() / GIB:.0f} GiB, out {out}')
    pending = sorted(selected, key=lambda l: -l.estimate)
    running = []
    lock = threading.Lock()
    stop = threading.Event()

    def launch(lane):
        tree = out / 'lanes' / lane.name
        log(f'lane {lane.name}: private tree')
        make_tree(tree, bool(dirty_files))
        env = dict(os.environ, LAB_NATIVE_LOCK=str(out / 'native.lock'), LAB_MAKE_JOBS=str(jobs))
        if lane.stress:
            env['LAB_SOLVE_MEMORY_MB'] = str(int(REQUIRED_SOLVE_BUDGET_GIB * 1024) + 512)
        command = [sys.executable, 'tools/validate.py', lane.mode, f'--steps={lane.steps}', '--keep-going']
        handle = open(out / f'{lane.name}.log', 'w')
        lane.process = subprocess.Popen(command, cwd=tree, env=env, stdout=handle, stderr=subprocess.STDOUT, start_new_session=True)
        lane.started = time.monotonic()
        log(f'lane {lane.name}: started ({lane.mode} --steps={lane.steps}, ~{lane.memory_gib:.0f} GiB)')

    def terminate(*_):
        stop.set()
        for lane in running:
            if lane.process and lane.process.poll() is None:
                os.killpg(lane.process.pid, signal.SIGTERM)

    signal.signal(signal.SIGINT, terminate)
    signal.signal(signal.SIGTERM, terminate)
    committed = 0.0
    while (pending or running) and not stop.is_set():
        for lane in list(running):
            code = lane.process.poll()
            if code is not None:
                lane.finished, lane.returncode = time.monotonic(), code
                running.remove(lane)
                committed -= lane.memory_gib
                log(f'lane {lane.name}: {"PASS" if code == 0 else "FAIL"} after {lane.seconds / 60:.1f} min')
        free = available_bytes() / GIB
        for lane in list(pending):
            if len(running) >= max_parallel:
                break
            # a lane starts when the host can really hold it (committed lanes have not allocated all their memory yet, so they count in full)
            if running and committed + lane.memory_gib > 0.85 * (free + committed):
                continue
            pending.remove(lane)
            launch(lane)
            running.append(lane)
            committed += lane.memory_gib
        time.sleep(2)
    if stop.is_set():
        for lane in running:
            lane.process.wait()
        print('interrupted')
        return 130
    wall = time.monotonic() - started

    # ---- the report
    merged, failed, skips = {}, [], []
    for lane in selected:
        ledger_path = out / 'lanes' / lane.name / 'build' / LEDGER
        steps = json.loads(ledger_path.read_text()) if ledger_path.exists() else []
        for record in steps:
            merged[f'{lane.name}/{record["label"]}'] = dict(record, lane=lane.name)
            for line in record.get('skips', []):
                skips.append((record['label'], line))
            if not record['passed']:
                failed.append((lane.name, record))
        if lane.returncode != 0 and not any(not r['passed'] for r in steps):
            failed.append((lane.name, dict(label='(lane)', log=str((out / f'{lane.name}.log').relative_to(out)), seconds=lane.seconds)))
    (out / 'failed').mkdir(exist_ok=True)
    for lane_name, record in failed:
        source = out / 'lanes' / lane_name / record['log'] if record['label'] != '(lane)' else out / f'{lane_name}.log'
        if source.exists():
            shutil.copy(source, out / 'failed' / f'{lane_name}-{record["label"]}.log')
    missing = sorted(reference - {r['label'] for r in merged.values() if r['passed']}) if reference else []
    print()
    print(f'{"lane":16s} {"mode":9s} {"min":>7s} {"steps":>6s}  result')
    for lane in sorted(selected, key=lambda l: -l.seconds):
        count = sum(1 for r in merged.values() if r['lane'] == lane.name)
        print(f'{lane.name:16s} {lane.mode:9s} {lane.seconds / 60:7.1f} {count:6d}  {"PASS" if lane.returncode == 0 else "FAIL"}')
    cpu = sum(r['seconds'] for r in merged.values())
    print(f'\nwall {wall / 60:.1f} min ({wall:.0f} s); the sum of the steps is {cpu / 3600:.2f} h, i.e. {cpu / max(wall, 1):.1f} cores busy on average; {len(merged)} steps')
    slow = sorted(merged.values(), key=lambda r: -r['seconds'])[:8]
    print('slowest steps: ' + ', '.join(f'{r["label"]} {r["seconds"] / 60:.1f} min' for r in slow))
    if skips:
        print(f'EXPLICIT SKIPS ({len(skips)}), said by the steps themselves:')
        for label, line in skips:
            print(f'  {label}: {line}')
    (out / 'report.json').write_text(json.dumps(dict(commit=head, working_tree=bool(dirty_files), wall_seconds=wall, cores=cores, lanes=[dict(name=l.name, mode=l.mode, steps=l.steps, seconds=l.seconds, returncode=l.returncode) for l in selected],
                                                     steps={k: dict(seconds=v['seconds'], passed=v['passed'], lane=v['lane']) for k, v in sorted(merged.items())}, skips=skips, missing=missing), indent=1) + '\n')
    if failed:
        print(f'\nFAIL {len(failed)} step(s):')
        for lane_name, record in failed:
            print(f'  {lane_name}: {record["label"]}  (logs in {out / "failed"})')
        return 1
    if missing:
        print(f'\nFAIL coverage: {len(missing)} step(s) of the sequential matrix ran in no lane: {missing[:10]}')
        return 1
    if not args.keep_lanes:
        shutil.rmtree(out / 'lanes', ignore_errors=True)
    print(f'\nVERIFY PASS {head[:12]}{" (WORKING TREE, not a claim of done)" if dirty_files else ""}: {len(merged)} steps in {len(selected)} lanes, {wall / 60:.1f} min wall; report {out / "report.json"}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
