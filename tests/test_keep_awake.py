#!/usr/bin/env python3
"""tools/keep_awake.py and the Makefile KEEP_AWAKE line (Phase UI-2, 0.1): while a run lives the Mac holds a display-sleep and a system-sleep assertion, and the assertion ends with the run.
Skipped (and said so) off macOS."""
import os
import re
import subprocess
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
if sys.platform != 'darwin':
    print('SKIP keep_awake: macOS only')
    sys.exit(0)


def assertions_for(pid):
    out = subprocess.run(['pmset', '-g', 'assertions'], capture_output=True, text=True).stdout
    kinds = set()
    for match in re.finditer(r'caffeinate\)?: .*?(PreventUserIdleSystemSleep|PreventUserIdleDisplaySleep|PreventSystemSleep|PreventDiskIdle).*?\n\s+Details: caffeinate asserting on behalf of Process ID (\d+)', out):
        if int(match.group(2)) == pid:
            kinds.add(match.group(1))
    return kinds


def wait_for(condition, seconds=5.0):
    end = time.time() + seconds
    while time.time() < end:
        if condition():
            return True
        time.sleep(0.1)
    return condition()


failures = 0


def check(ok, message):
    global failures
    print(('PASS' if ok else 'FAIL'), 'keep_awake:', message)
    failures += 0 if ok else 1


# 1. the Python helper, from a child process that we can watch end
child = subprocess.Popen([sys.executable, '-c', 'import sys,time;sys.path.insert(0,%r);from keep_awake import keep_awake;keep_awake();time.sleep(6)' % str(root / 'tools')])
check(wait_for(lambda: {'PreventUserIdleDisplaySleep', 'PreventUserIdleSystemSleep'} <= assertions_for(child.pid)), 'the helper prevents display and system sleep while its process lives')
child.wait()
check(wait_for(lambda: not assertions_for(child.pid)), 'the assertion ends with the process that asked for it')
# 2. the opt-out
env = dict(os.environ, LAB_KEEP_AWAKE='0')
child = subprocess.Popen([sys.executable, '-c', 'import sys,time;sys.path.insert(0,%r);from keep_awake import keep_awake;keep_awake();time.sleep(2)' % str(root / 'tools')], env=env)
time.sleep(1.0)
check(not assertions_for(child.pid), 'LAB_KEEP_AWAKE=0 opts out')
child.wait()
# 3. the Makefile line: the recipe shell's parent is make; the assertion is tied to it
makefile = (root / 'Makefile').read_text()
line = re.search(r'^KEEP_AWAKE = (command -v caffeinate.*)$', makefile, re.M)
check(line is not None, 'Makefile defines KEEP_AWAKE for Darwin')
if line:
    recipe = line.group(1).replace('$$PPID', '$PPID')
    holder = subprocess.Popen(['sh', '-c', recipe + '; sleep 3'])   # sh's parent is this process: that is the "make" the assertion follows
    check(wait_for(lambda: {'PreventUserIdleDisplaySleep'} <= assertions_for(os.getpid())), 'the Makefile line asserts on behalf of its parent')
    holder.wait()
for target in ('verify:', 'verify-sequential:', 'verify-fast:', 'acceptance: $(BUILD)/lab'):
    block = makefile[makefile.index('\n' + target) + 1:]
    check(block.split('\n')[1].strip() == '@$(KEEP_AWAKE)', 'target %s starts with the assertion' % target.rstrip(':'))
sys.exit(1 if failures else 0)
