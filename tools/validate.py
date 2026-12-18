#!/usr/bin/env python3
"""Current native regression matrix; outputs stay in ignored build state.
Linux uses Xvfb; Darwin arm64 uses the actual Cocoa/Metal application.
"""
from pathlib import Path
import json
import fcntl
import hashlib
import os
import platform
import shlex
import shutil
import re
import subprocess
import sys
import time

from keep_awake import keep_awake
keep_awake()   # tools/keep_awake.py: the matrix drives real windows for a long time
root = Path(__file__).resolve().parents[1]
os.chdir(root)
macos = sys.platform == 'darwin'
if sys.platform != 'linux' and not (macos and platform.machine() == 'arm64'):
    raise SystemExit('Native Linux or Darwin/arm64 required.')
env = dict(os.environ, TMPDIR=str(root/'tmp'), PYTHONDONTWRITEBYTECODE='1',
           LAB_STATE_DIR=os.environ.get('LAB_STATE_DIR', str(root/'.local')), LAB_RESOURCE_DIR=str(root))
(root/'tmp').mkdir(exist_ok=True)
(root/'build').mkdir(exist_ok=True)
fingerprint=hashlib.sha256()
for path in sorted([root/'Makefile']+[p for folder in ('src','include','tests','tools','examples') for p in (root/folder).rglob('*') if p.is_file() and '__pycache__' not in p.parts]):
    fingerprint.update(str(path.relative_to(root)).encode());fingerprint.update(path.read_bytes())
source_digest=fingerprint.hexdigest()
record_path = root/'build'/('current-macos-validation.json' if macos else 'current-validation.json')
records = json.loads(record_path.read_text()) if record_path.exists() else []

keep_going = '--keep-going' in sys.argv   # report every failing step instead of stopping at the first
dry = '--dry-run' in sys.argv             # print the label of every step that would run (PLAN <label>) and run none: tools/verify.py checks its lanes against it
failures = []


def sanitizer_compiler():
    """The compiler of the sanitize mode. docs/DEVELOPMENT.md documents Clang 18 with its matching runtime and stack-use-after-return detection ON as THE sanitizer configuration: GCC 13's ASan
    fake stack makes a CFD step of the transfer workflow take 12.6 s instead of 31 ms on the DGX (the workflow then dies of its own 3600 s session budget). So: CC from the environment if set;
    otherwise clang if it can link the sanitizers (the Mac, or a host with compiler-rt); otherwise clang with the validation-only runtime extracted under tmp/clang-runtime (the DGX, see
    docs/DEVELOPMENT.md); gcc only as a last resort, said loudly."""
    probe = root/'tmp'/'sanitizer-probe'
    probe.mkdir(exist_ok=True)
    (probe/'t.c').write_text('int main(void){return 0;}\n')
    def works(cc):
        try:
            built = subprocess.run(shlex.split(cc) + ['-O1', '-fsanitize=address,undefined', str(probe/'t.c'), '-o', str(probe/'t')], capture_output=True)
            return built.returncode == 0 and subprocess.run([str(probe/'t')], capture_output=True).returncode == 0
        except OSError:
            return False
    if os.environ.get('CC'):
        return os.environ['CC'], 'CC from the environment'
    candidates = ['clang']
    for resource in sorted((root/'tmp/clang-runtime/root/usr/lib').glob('llvm-*/lib/clang/*')):
        installed = Path('/usr/lib') / resource.relative_to(root/'tmp/clang-runtime/root/usr/lib') / 'include'
        candidates.append(f'clang -resource-dir={resource} -isystem {installed}')
    for cc in candidates:
        if works(cc):
            return cc, 'clang with the sanitizer runtime' if cc == 'clang' else 'clang with the extracted validation-only runtime'
    return 'cc', 'WARNING: no clang sanitizer runtime found, falling back to the default compiler; GCC 13 ASan makes the long CFD workflows about 400 times slower'


this_run = set()   # labels of the steps this invocation actually ran (the ledger also keeps the earlier ones)
skipped = []     # (label, line): every line a step printed that starts with SKIP is an EXPLICIT skip (a platform or resource limit said by the test itself); the summary lists them all


class Lock:
    """An exclusive advisory lock on a file shared by concurrent lanes (tools/verify.py). The native acceptance harness picks its Xvfb display from a free port and writes its XKB files to one fixed
    directory, so two lanes must not run it at the same moment; the steps are seconds long. No LAB_NATIVE_LOCK in the environment: no lock."""
    def __init__(self, path):
        self.path = path
    def __enter__(self):
        self.handle = open(self.path, 'a') if self.path else None
        if self.handle:
            fcntl.flock(self.handle, fcntl.LOCK_EX)
    def __exit__(self, *exc):
        if self.handle:
            fcntl.flock(self.handle, fcntl.LOCK_UN)
            self.handle.close()


def run(label, args, lock=None):
    if dry:
        print(f'PLAN {label}', flush=True)
        return
    if "--resume" in sys.argv and any(r["label"] == label and r["passed"] and r.get("source_digest")==source_digest for r in records):
        print(f"REUSE verified checkpoint {label}", flush=True)
        return
    path = root/'build'/f'current-{"macos" if macos else "final"}-{label}.log'
    with Lock(lock):
        start = time.monotonic()
        print(f'START {label}', flush=True)
        with path.open('w') as log:
            result = subprocess.run(args, env=env, stdout=log, stderr=subprocess.STDOUT)
    text = path.read_text(errors='replace')
    # UBSan may recover and return zero: diagnostics still fail this gate.
    diagnostic = re.search(r'ERROR: (?:AddressSanitizer|LeakSanitizer)|runtime error:|SUMMARY: .*Sanitizer', text)
    passed = result.returncode == 0 and diagnostic is None
    skips = [line.strip()[:240] for line in text.splitlines() if line.startswith('SKIP')]
    skipped.extend((label, line) for line in skips)
    this_run.add(label)
    records[:] = [r for r in records if r['label'] != label]
    records.append(dict(label=label, passed=passed, source_digest=source_digest,
                        seconds=time.monotonic()-start, log=str(path.relative_to(root)), **({'skips': skips} if skips else {})))
    record_path.write_text(json.dumps(records, indent=2)+'\n')
    print(f'{"PASS" if passed else "FAIL"} {label} ({records[-1]["seconds"]:.1f}s)' + (f' [{len(skips)} explicit SKIP]' if skips else ''), flush=True)
    if not passed:
        if keep_going:
            failures.append((label, str(path.relative_to(root))))
            return
        raise SystemExit(f'Inspect {path}')

focused = '--fluid-only' in sys.argv
native_only = '--native-only' in sys.argv
workflows_only = '--workflows-only' in sys.argv
fast = '--fast' in sys.argv
c_tests = '--no-c-tests' not in sys.argv            # the Makefile target verify-fast runs its own (CUDA-inclusive) `make test` first
steps_arg = [a for a in sys.argv[1:] if a.startswith('--steps=')]
# Phase 24B (0.1). The workflows of tests/test_<name>.py that the matrix runs per mode; those that take minutes in release (measured on the DGX: 1230 s, 204 s and ~780 s) are SLOW and are left
# out of the fast level; every other one takes under 35 s in release.
WORKFLOWS = ('agent_protocol','agent_schema','agent_sessions','agent_providers','mcp_bridge','material_library_agent','structural_dynamics_agent','portable_golden','thermal_agent','structural_agent','fluid_agent','thermal_fem_agent','verification_agent','compute_agent','nonlinear_agent','advanced_fluid_agent','fluid_transfer_agent','autodesign','autodesign_campaign','autodesign_driver','autodesign_pool','reduced_agent','fidelity_agent','open_section_agent','local_verification','local_stress','submodel_validation','boundary_agent','requirement_golden','requirement_agent','jobs_agent','requirement_autodesign','task_agent','results_agent','idealization_agent','resources_agent','plastic_shell_agent')
SLOW_WORKFLOWS = ('autodesign_driver','local_stress','requirement_autodesign')
# Phase 24B. requirement_autodesign (B5) runs the global gates of the Box with AutoDesign's own ladders (about 13 min in release) to compare two implementations of the same LOGIC; the logic does not depend on the
# build mode and its C half runs under ASan / UBSan in tests/test_requirement.c and test_requirement_agent.py, so the real-solve comparison is run in release only. Said here, not hidden.
RELEASE_ONLY_WORKFLOWS = ('requirement_autodesign',)
QUICK_WORKFLOWS = tuple(name for name in WORKFLOWS if name not in SLOW_WORKFLOWS)
# --steps=core,quick-workflows,local_stress,native,generators : run only these kinds of step (tools/verify.py gives every concurrent lane its own subset). Kinds: core (build and the C tests), build (the build
# alone), workflows, quick-workflows, any workflow name, native (acceptance), generators (the portability and generated-source checks). Without --steps every kind runs.
only = set(steps_arg[0][len('--steps='):].split(',')) if steps_arg else None
if only is not None and not only <= {'core','build','workflows','quick-workflows','native','generators','tsan',*WORKFLOWS}:
    raise SystemExit(f'unknown step kind(s): {sorted(only - {"core","build","workflows","quick-workflows","native","generators","tsan",*WORKFLOWS})}')
def wanted(kind):
    if only is None:
        return True
    return kind in only or (kind in WORKFLOWS and ('workflows' in only or ('quick-workflows' in only and kind in QUICK_WORKFLOWS)))
def workflows_wanted(mode):
    return [name for name in WORKFLOWS if wanted(name) and not (fast and name in SLOW_WORKFLOWS) and not (mode != 'release' and name in RELEASE_ONLY_WORKFLOWS)]
native_lock = os.environ.get('LAB_NATIVE_LOCK')
jobs = os.environ.get('LAB_MAKE_JOBS', '4')
modes = [v for v in sys.argv[1:] if not v.startswith('--')] or (['release'] if fast else ['release', 'debug', 'sanitize'])
for mode in modes:
    if mode not in ('release','debug','sanitize'):
        raise SystemExit('Choose release debug sanitize')
    flags = '-std=c17 -g -Wall -Wextra -Wpedantic -Werror '
    flags += {'release':'-O2','debug':'-O0 -g3',
              'sanitize':'-O1 -fno-omit-frame-pointer -fsanitize=address,undefined'}[mode]
    make = ['make',f'-j{jobs}']+(['-k'] if keep_going else [])+[f'BUILD=build/{mode}',f'CFLAGS={flags}']
    compiler = os.environ.get('CC', 'cc')
    if mode == 'sanitize' and not dry:
        compiler, why = sanitizer_compiler()
        make.append(f'CC={compiler}')
        env.setdefault('ASAN_OPTIONS', 'detect_stack_use_after_return=1')      # the documented configuration: no suppression, no weaker mode
        env.setdefault('UBSAN_OPTIONS', 'halt_on_error=1')
        print(f'SANITIZE compiler: {compiler} ({why}); ASAN_OPTIONS={env["ASAN_OPTIONS"]} UBSAN_OPTIONS={env["UBSAN_OPTIONS"]}', flush=True)
    # make does not know that the compiler changed: objects left by another compiler (a `make sanitize` with gcc, an older matrix) would be linked into the new binary. The build directory remembers
    # what built it; a different toolchain, or an unknown one in the sanitize mode, starts from scratch (Phase 24A: a gcc object of the CFD solver in a clang build made one CFD step 6.8 s instead of 31 ms).
    toolchain = f'{compiler}|{flags}'
    build_dir = root/'build'/mode
    stamp = build_dir/'.toolchain'
    if not dry:
        if build_dir.exists() and (stamp.read_text() != toolchain if stamp.exists() else mode == 'sanitize'):
            print(f'BUILD {build_dir.relative_to(root)}: built by another toolchain, rebuilt from scratch', flush=True)
            shutil.rmtree(build_dir)
        build_dir.mkdir(parents=True, exist_ok=True)
        stamp.write_text(toolchain)
    selected = workflows_wanted(mode) if not native_only and not focused else []
    native_wanted = wanted('native')
    if wanted('core') and c_tests or focused:
        run(mode+('-native-build' if native_only else '-workflow-build' if workflows_only else '-fluid-hardening' if focused else '-core'), make+(['all'] if native_only or workflows_only else ['all','test-fluid-network','test-cfd','test-cfd-validation','test-fluid-coupling','test-fluid-failures'] if focused else ['all','test']))
    elif wanted('core') or wanted('build') or selected or native_wanted:
        peers = ['build/' + mode + '/agent_peers'] if env.get('LAB_TEST_SOCKETPAIR') else []
        run(mode+'-build', make+['all']+peers)
    for name in (() if native_only else ('agent_schema','fluid_agent') if focused else selected):
        run(mode+'-'+name, [sys.executable,f'tests/test_{name}.py',f'build/{mode}/labctl'])
    appearance = Path(env['LAB_STATE_DIR'])/'appearance.txt'
    previous = appearance.read_bytes() if appearance.exists() else None
    try:
        for theme in (() if not native_wanted and not native_only else (('dark','light','system') if macos else ('dark','light')) if mode=='release' and not fast else ('dark',)):
            for acceptance in (('fluid-',) if focused else ('','shell-','cad-','mechanics-','electrical-','agent-','thermal-','study-','assistant-','fluid-','readable-')):
                with Lock(native_lock):          # the theme file is read by the harness, so it is written under the same lock
                    if not dry:
                        appearance.write_text(theme.capitalize()+'\n')
                    run(mode+'-native-'+theme+'-'+(acceptance or 'foundation'),
                        [sys.executable,'tools/run_native_macos.py' if macos else 'tools/run_acceptance.py',f'build/{mode}/lab',f'--{acceptance}acceptance'])
    finally:
        if dry:
            pass
        elif previous is None:
            appearance.unlink(missing_ok=True)
        else:
            appearance.write_bytes(previous)
if wanted('tsan') and not fast:      # `make tsan` and the full matrix; the fast level leaves it out (minutes under the sanitizer)
    run('tsan', [sys.executable, 'tools/tsan.py'])     # Phase 24B-E hard gate: the new thread code under ThreadSanitizer (tools/tsan.py explains the host requirements)
if wanted('generators'):
    for tool in ('check_portability','verify_vendor','generate_shaders','generate_icons','generate_thermal_records','generate_structural_records','generate_fluid_records','generate_thermal_fem_records','generate_verification_records','generate_field_meta'):
        run(tool, [sys.executable, f'tools/{tool}.py'] + (['--check'] if tool.startswith('generate_') else []))
if dry:
    raise SystemExit(0)
# ---- the report: measured time of every step (the verification levels are defined by these numbers, docs/DEVELOPMENT.md) and every explicit skip
executed = [r for r in records if r['label'] in this_run]
per_mode = {mode: sum(r['seconds'] for r in executed if r['label'].startswith(mode + '-')) for mode in ('release','debug','sanitize')}
print('TIMES ' + ', '.join(f'{mode} {seconds:.0f} s' for mode, seconds in per_mode.items() if seconds) + f', total {sum(r["seconds"] for r in executed):.0f} s over {len(executed)} steps; slowest: ' +
      ', '.join(f'{r["label"]} {r["seconds"]:.0f} s' for r in sorted(executed, key=lambda r: -r['seconds'])[:4]), flush=True)
if skipped:
    print(f'EXPLICIT SKIPS ({len(skipped)}), said by the steps themselves:', flush=True)
    for label, line in skipped:
        print(f'  {label}: {line}', flush=True)
if failures:
    print(f'FAIL {len(failures)} step(s):', flush=True)
    for label, log in failures:
        print(f'  {label}  ({log})', flush=True)
    raise SystemExit(1)
print('PASS '+('Current native acceptance' if native_only else 'Current focused fluid hardening' if focused else 'Fast verification level' if fast else 'Selected steps' if only is not None else 'Current regression matrix')+('; native macOS Cocoa/Metal' if macos else '; Linux, native macOS not tested'), flush=True)
