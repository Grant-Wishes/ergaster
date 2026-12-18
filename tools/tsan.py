#!/usr/bin/env python3
"""The ThreadSanitizer gate of Phase 24B-E (solves in worker threads): `make tsan`.

    python3 tools/tsan.py [--keep]

What it does, in this order, and why:
  1. PROBE. A ten-line program with two racing threads is built with -fsanitize=thread and run the way the gate will run everything. The probe must be REPORTED as a data race. If the
     sanitizer cannot run on this host the gate FAILS on Linux (a hard gate is not skipped because the tool is missing) and is an explicit counted SKIP elsewhere.
     Linux aarch64 note (the DGX, measured): the gcc 13 ThreadSanitizer aborts with `unexpected memory mapping` under address-space randomization, so every run is wrapped in
     `setarch <machine> -R`, which only switches randomization off for that process. The Clang 18 runtime extracted for the ASan matrix has no tsan library; gcc is the compiler here, clang on macOS.
  2. BUILD. The whole core and the tests below are compiled with -fsanitize=thread -O1 -g in build/tsan (no suppression file, no annotation: a diagnostic is a failure).
  3. CANARY. tests/test_job_canary.c races on purpose. If ThreadSanitizer does not report it the gate fails: silence from a blind tool would prove nothing.
  4. THE TESTS. tests/test_job.c --quick (snapshot isolation under forced overlap, frozen memory budget, cancellation at every stage and at random instants, deadline, queue, verification jobs, a short storm of three workers),
     tests/test_task_gate.c --quick (Phase 24C: the task engine on real solves, workers of one point side by side, cancellation at random instants, determinism) and tests/test_jobs_agent.py and test_task_agent.py
     with a ThreadSanitizer labctl (the same through the Engineering API: start, progress, cancel, publication into a session, edits during a solve; a task run and an external agent).
  ThreadSanitizer is run with halt_on_error=1 and exitcode=66; any report, any non-zero exit, any 'ThreadSanitizer' line in the output fails the gate.
"""
import os
import platform
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
os.chdir(root)
linux = sys.platform == 'linux'
compiler = os.environ.get('TSAN_CC') or ('gcc' if linux else 'clang')
machine = platform.machine()
options = 'halt_on_error=1 exitcode=66 second_deadlock_stack=1 history_size=4'
wrap = ['setarch', machine, '-R'] if linux and shutil.which('setarch') else []
env = dict(os.environ, TSAN_OPTIONS=options, TMPDIR=str(root / 'tmp'))
(root / 'tmp').mkdir(exist_ok=True)
flags = '-std=c17 -O1 -g -fno-omit-frame-pointer -fsanitize=thread -Wall -Wextra -Wpedantic -Werror'


def skip(reason):
    print(f'SKIP ThreadSanitizer gate: {reason}')
    raise SystemExit(0 if not linux else 1)


def run(command, **kw):
    return subprocess.run(command, env=env, capture_output=True, text=True, **kw)


def probe():
    with tempfile.TemporaryDirectory(dir=root / 'tmp') as temp:
        source = Path(temp) / 'race.c'
        source.write_text(Path('tests/test_job_canary.c').read_text())
        build = run([compiler, *shlex.split(flags), '-pthread', str(source), '-o', str(Path(temp) / 'race')])
        if build.returncode:
            skip(f'{compiler} cannot build with -fsanitize=thread here: {build.stderr.strip()[:300]}')
        out = run([*wrap, str(Path(temp) / 'race')])
        if 'ThreadSanitizer' not in out.stdout + out.stderr:
            skip('the probe (two racing threads) was not reported: ' + (out.stderr.strip()[:300] or f'exit {out.returncode}, no report'))
        return True


def main():
    began = time.monotonic()
    if not shutil.which(compiler):
        skip(f'{compiler} not found')
    probe()
    print(f'probe: {compiler} -fsanitize=thread reports a deliberate race ({"setarch " + machine + " -R" if wrap else "no ASLR workaround needed"})', flush=True)
    build = subprocess.run(['make', '-j10', 'BUILD=build/tsan', f'CC={compiler}', f'CFLAGS={flags}', 'build/tsan/test_job', 'build/tsan/test_job_canary', 'build/tsan/test_task_gate', 'build/tsan/labctl'], env=env, capture_output=True, text=True)
    if build.returncode:
        print(build.stdout[-3000:] + build.stderr[-3000:])
        raise SystemExit('FAIL: the ThreadSanitizer build failed')
    canary = run([*wrap, 'build/tsan/test_job_canary'])
    if 'WARNING: ThreadSanitizer: data race' not in canary.stderr:
        print(canary.stdout + canary.stderr)
        raise SystemExit('FAIL: ThreadSanitizer did not report the canary: the gate is blind')
    print('canary: reported, as it must be', flush=True)
    failed = []
    for label, command in (('test_job --quick', [*wrap, 'build/tsan/test_job', '--quick']),
                           ('test_task_gate --quick', [*wrap, 'build/tsan/test_task_gate', '--quick']),
                           ('test_jobs_agent.py', [sys.executable, 'tests/test_jobs_agent.py', 'build/tsan/labctl-tsan']),
                           ('test_task_agent.py', [sys.executable, 'tests/test_task_agent.py', 'build/tsan/labctl-tsan'])):
        if label.endswith('_agent.py'):
            wrapper = root / 'build/tsan/labctl-tsan'      # the test spawns the executable itself: a script that runs the sanitized labctl the way the gate runs everything
            wrapper.write_text('#!/bin/sh\nexec ' + ' '.join(shlex.quote(a) for a in [*wrap, str(root / 'build/tsan/labctl')]) + ' "$@"\n')
            wrapper.chmod(0o755)
        started = time.monotonic()
        out = run(command)
        text = out.stdout + out.stderr
        clean = out.returncode == 0 and 'ThreadSanitizer' not in text
        print(f'{"PASS" if clean else "FAIL"} {label} ({time.monotonic() - started:.0f} s)', flush=True)
        if not clean:
            failed.append(label)
            print(text[-6000:])
    if failed:
        raise SystemExit(f'FAIL: ThreadSanitizer found problems in: {", ".join(failed)}')
    print(f'PASS ThreadSanitizer gate: {compiler} -fsanitize=thread -O1, probe and canary reported, test_job, the task engine on real solves and the Engineering API jobs and tasks clean ({time.monotonic() - began:.0f} s)')


if __name__ == '__main__':
    main()
