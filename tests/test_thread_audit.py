#!/usr/bin/env python3
"""Phase 24B-E: the thread-safety audit of the code a solve worker can reach, kept as a test so that it cannot go stale.

A worker thread (src/numerics/job.c) runs the solvers of src/structural, src/numerics, src/thermal, src/cad, src/geometry, src/core and src/compute on a private snapshot of the definition.
That is safe only while this code shares no mutable state. The audit found two pieces in the whole tree (and one in the platform layer that a worker never reaches):

  * src/structural/budget.c  budget_override_mb: written by the API on the authoritative thread, read at solve start -> now _Atomic, and a worker reads a frozen thread-local number instead
  * src/core/ownership.c     owned[32]: the registry of writer locks, touched only by lab_editor_* on the authoritative thread (documented in include/lab/job.h) -> allowlisted here

This test fails when a new file-scope or function-local `static` that is neither const, _Thread_local nor _Atomic appears in those directories, or when one of the libc functions that keep hidden
state (rand, strtok, localtime, strerror, setlocale, getenv, ...) is called from them, unless the change adds the line to the allowlist below WITH the reason. It is a guard, not a proof: the proof
is `make tsan`.

    python3 tests/test_thread_audit.py
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIRECTORIES = ("core", "cad", "geometry", "numerics", "structural", "thermal", "compute")
STATIC_ALLOWED = {
    ("core/ownership.c", "owned"): "writer-lock registry; only the authoritative thread opens, saves and closes editors (job.h contract); a worker owns no editor handle",
}
CALL_ALLOWED = {
    ("structural/budget.c", "getenv"): "read on the calling thread when the job is started; a worker reads the frozen thread-local number first (see lab_structural_memory_budget)",
    ("numerics/result_store.c", "getenv"): "TMPDIR for the scratch directory of a copy; the result store belongs to the editor and is used on the authoritative thread only (result_store.h): a worker never reaches it",
    ("numerics/result_store.c", "readdir"): "copy, measure and remove the directory of one result; authoritative thread only, same reason",
}
HIDDEN_STATE = ("rand", "srand", "strtok", "localtime", "gmtime", "asctime", "ctime", "strerror", "setlocale", "getenv", "setenv", "putenv", "tmpnam", "readdir", "getpwnam", "inet_ntoa", "signal")


def strip(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return re.sub(r'"(?:\\.|[^"\\])*"', '""', text)


def statics(text):
    """(name) of every `static` object declaration that is not const / thread-local / atomic. Function definitions and prototypes are skipped: a '(' before any '=' or ';' marks them."""
    found = []
    for match in re.finditer(r"(?<![\w])static\b([^;{}]*)([;{=])", text):
        head, end = match.group(1), match.group(2)
        if "(" in head:                       # a function (definition or prototype), or a function-pointer type
            if not re.search(r"\(\s*\*\s*\w+\s*\)", head):
                continue
        if re.search(r"\b(const|_Thread_local|_Atomic|inline)\b", head):
            continue
        if end == "{" and "=" not in head:    # `static struct X {` type definition or a function body
            continue
        pointer = re.search(r"\(\s*\*\s*(\w+)\s*\)", head)
        name = [pointer.group(1)] if pointer else re.findall(r"[A-Za-z_]\w*", head.split("[")[0])
        if name:
            found.append(name[-1])
    for match in re.finditer(r"(?<![\w])static\s+(?:struct|union|enum)\s*\w*\s*\{[^{}]*\}\s*(\w+)", text):    # a static object of an anonymous or inline-defined type
        found.append(match.group(1))
    return found


def self_check():
    """The scanner must see what it is meant to see: a guard that finds nothing proves nothing."""
    sample = strip("""static double cache[4]; static const int k = 1; static _Thread_local int t; static _Atomic int a; static int f(void){ static int n = 0; return n; }
                      static unsigned (*table)(int) = 0; static struct Foo { int x; } foo; static inline int g(void){ return 1; } char *s = strtok(a, b);""")
    assert sorted(statics(sample)) == ["cache", "foo", "n", "table"], statics(sample)
    assert re.search(r"(?<![\w.>])strtok\s*\(", sample)


def main():
    self_check()
    problems = []
    seen_static, seen_call = set(), set()
    for directory in DIRECTORIES:
        for path in sorted((ROOT / "src" / directory).glob("*.c")):
            relative = f"{directory}/{path.name}"
            text = strip(path.read_text())
            for name in statics(text):
                if (relative, name) in STATIC_ALLOWED:
                    seen_static.add((relative, name))
                else:
                    problems.append(f"{relative}: mutable static '{name}' reachable from a solve worker; make it const, _Thread_local or _Atomic, or justify it in tests/test_thread_audit.py")
            for function in HIDDEN_STATE:
                if re.search(rf"(?<![\w.>]){function}\s*\(", text):
                    if (relative, function) in CALL_ALLOWED:
                        seen_call.add((relative, function))
                    else:
                        problems.append(f"{relative}: calls {function}(), which keeps hidden state; use the reentrant form or justify it in tests/test_thread_audit.py")
    for key in sorted(set(STATIC_ALLOWED) - seen_static):
        problems.append(f"allowlist entry {key} no longer matches the source: remove it")
    for key in sorted(set(CALL_ALLOWED) - seen_call):
        problems.append(f"allowlist entry {key} no longer matches the source: remove it")
    if problems:
        print("\n".join(problems))
        print("FAIL thread-safety audit")
        return 1
    print(f"PASS thread-safety audit: {sum(1 for d in DIRECTORIES for _ in (ROOT / 'src' / d).glob('*.c'))} files in {len(DIRECTORIES)} directories, no unlisted mutable static, "
          f"no hidden-state libc call ({len(STATIC_ALLOWED)} + {len(CALL_ALLOWED)} justified entries)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
