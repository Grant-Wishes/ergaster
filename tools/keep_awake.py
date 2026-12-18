"""Keeps a Mac awake for as long as the calling process lives (Phase UI-2, 0.1).

A verification run takes tens of minutes to hours and drives real windows. When the display or the system sleeps, the display link stops, the frames stop and a step that waits for them times out;
the run then fails for a reason that has nothing to do with the code. `keep_awake()` starts `caffeinate -dimsu -w <pid>` (display, idle, disk and system sleep prevented, the user declared active);
`-w` ties its life to this process, so it ends when the script ends, normally or not, and nothing is left behind. Elsewhere (Linux, a Mac without caffeinate) it does nothing.
Set LAB_KEEP_AWAKE=0 to opt out. Makefile: the same assertion for the targets that are not Python scripts (KEEP_AWAKE).
"""
import os
import shutil
import subprocess
import sys


def keep_awake():
    if sys.platform != 'darwin' or os.environ.get('LAB_KEEP_AWAKE') == '0':
        return None
    exe = shutil.which('caffeinate')
    if not exe:
        return None
    return subprocess.Popen([exe, '-dimsu', '-w', str(os.getpid())], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
