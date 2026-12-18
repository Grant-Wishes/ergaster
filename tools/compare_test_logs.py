#!/usr/bin/env python3
"""Compare the stdout of two `make test` runs (for example the Mac and the DGX), number by number.

    python3 tools/compare_test_logs.py MAC.log DGX.log [--rel 1e-9] [--json out.json] [--show 80]

The log is cut into invocations (a line that starts with `build/<mode>/test_` or `python3 tests/` is the echoed command of
the Makefile). The output lines of two invocations are paired by position; the pairing is refused when the text around the
numbers differs. A number is then compared with the others in the same position:

  EQUAL     identical token
  CLOSE     relative difference <= --rel
  PRINTED   larger than --rel but within one unit of the last printed digit of both tokens: the two machines cannot be
            told apart at the precision the test prints (a higher-precision measurement is needed to decide)
  DIFFERS   anything else (integers must be equal; a different integer is a DIFFERS, not rounded)
  NOISE     a residual / error / divergence / equilibrium-like quantity below 1e-6 in absolute value on both machines: the exact
            value is zero or the quantity is a round-off measurement, so a relative difference means nothing (listed, never silent)
  SMALL     both values below --floor (default 1e-8) in absolute value and not explained by a label: a round-off diagnostic (residuals, errors against an exact
            value of zero, force imbalance of a rigid motion) whose digits are noise on any two compilers; counted per invocation and kept in the JSON, never silent
  COUNT     an iteration-like integer (iterations, probes, factorizations, cutbacks...) that differs: iterative solvers and path
            followers are sensitive to the last bit (listed; inertia, critical-point counts and DOF counts are NEVER COUNT)
  TIMING    a duration, ignored on purpose (a token followed by `s`, `ms`, `us`, or in a line that says seconds / elapsed / wall)

Exit code 0 when no DIFFERS and no structural mismatch, 1 otherwise.
"""
import argparse
import json
import re
import sys
from collections import Counter, OrderedDict

NUMBER = re.compile(r'(?<![\w.])[-+]?(?:\d+\.\d*|\.\d+|\d+)(?:[eE][-+]?\d+)?(?![\w.]*[A-Za-z_])')
COMMAND = re.compile(r'^(?:build/\w+/(?:test_|bench_)\S*|python3 tests/\S+|python3 tools/\S+)')
NOISE_LINE = re.compile(r'^(?:cc |ar |c\+\+ |make[:\[]|/usr/bin/time|real |user |sys |mkdir |rm |touch |nvcc )')
TIMING_AFTER = re.compile(r'^\s*(?:s|ms|us|µs|sec|secs|seconds|min|GB/s|MB/s|Mflop|GFLOP|x)\b')
NOISE_LABEL = re.compile(r'(?:error|residual|divergence|equilibrium|speed|drift|imbalance|asymmetry|defect|mismatch|noise|round)\w*[^\d+-]{0,24}$', re.I)
COUNT_LABEL = re.compile(r'(?:iterations?|iters?|\bit|cutbacks?|factorizations?|probes?|evaluations?|ticks|rejected|attempts|restarts|\blinear|solves|Newton)\W{0,4}$', re.I)
TIMING_LINE = re.compile(r'\b(?:seconds|elapsed|wall|walltime|timing|speedup|throughput|bench|per second|/s)\b', re.I)


def parse(path):
    groups = OrderedDict()
    counter = Counter()
    current = None
    with open(path, errors='replace') as handle:
        for line in handle:
            line = re.sub(r'(\d)(ms|us|s)\b', r'\1 \2', line.rstrip('\n'))   # `wall=0.002s` is a duration: separate the unit so that the number is recognised and ignored
            if COMMAND.match(line):
                counter[line] += 1
                current = (line, counter[line])
                groups[current] = []
                continue
            if NOISE_LINE.match(line) or current is None:
                continue
            groups[current].append(line)
    return groups


def tokens(line):
    return [(m.start(), m.end(), m.group()) for m in NUMBER.finditer(line)]


def skeleton(line, spans):
    out, last = [], 0
    for start, end, _ in spans:
        out.append(line[last:start])
        out.append('#')
        last = end
    out.append(line[last:])
    return ''.join(out)


def decimals(token):
    """Unit of the last printed digit of a token, as a relative-to-value quantity is computed by the caller."""
    mantissa, _, exponent = token.lower().partition('e')
    exp = int(exponent) if exponent else 0
    if '.' in mantissa:
        frac = len(mantissa.split('.')[1])
    else:
        frac = 0
    return 10.0 ** (exp - frac)


def classify(a, b, rel):
    if a == b:
        return 'EQUAL', 0.0
    va, vb = float(a), float(b)
    integer = not any(c in a + b for c in '.eE')
    if integer:
        return 'DIFFERS', abs(va - vb) / max(abs(va), abs(vb), 1.0)
    if va == vb:
        return 'EQUAL', 0.0
    scale = max(abs(va), abs(vb))
    diff = abs(va - vb) / scale
    if diff <= rel:
        return 'CLOSE', diff
    if abs(va - vb) <= max(decimals(a), decimals(b)) * 1.0000001:
        return 'PRINTED', diff
    return 'DIFFERS', diff


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('first')
    parser.add_argument('second')
    parser.add_argument('--rel', type=float, default=1e-9)
    parser.add_argument('--floor', type=float, default=1e-8)
    parser.add_argument('--json')
    parser.add_argument('--show', type=int, default=80, help='lines of DIFFERS / structural mismatches to print')
    args = parser.parse_args()
    one, two = parse(args.first), parse(args.second)
    summary = Counter()
    findings, structure = [], []
    per_invocation = {}
    only_one = [k for k in one if k not in two]
    only_two = [k for k in two if k not in one]
    for key in one:
        if key not in two:
            continue
        a_lines, b_lines = one[key], two[key]
        if len(a_lines) != len(b_lines):
            structure.append(dict(invocation=key[0], occurrence=key[1], kind='LINE_COUNT', first=len(a_lines), second=len(b_lines)))
        for index, (a_line, b_line) in enumerate(zip(a_lines, b_lines)):
            ta, tb = tokens(a_line), tokens(b_line)
            if skeleton(a_line, ta) != skeleton(b_line, tb):
                structure.append(dict(invocation=key[0], occurrence=key[1], kind='TEXT', line=index, first=a_line[:200], second=b_line[:200]))
                continue
            timing_line = bool(TIMING_LINE.search(a_line))
            timing_labels = all(word in a_line for word in ('assembly', 'solve', 'total'))   # `assembly 0.007 solve 0.005 total 0.014` (test_nonlinear_shell_solve)
            for (sa, ea, xa), (sb, eb, xb) in zip(ta, tb):
                if TIMING_AFTER.match(a_line[ea:]) or timing_line or (timing_labels and re.search(r'(?:assembly|solve|total)\s*$', a_line[:sa])):
                    summary['TIMING'] += 1
                    continue
                verdict, diff = classify(xa, xb, args.rel)
                if verdict == 'DIFFERS':
                    before = a_line[:sa]
                    integer = not any(c in xa + xb for c in '.eE')
                    if integer and COUNT_LABEL.search(before):
                        verdict = 'COUNT'
                    elif not integer and abs(float(xa)) < 1e-6 and abs(float(xb)) < 1e-6 and NOISE_LABEL.search(before):
                        verdict = 'NOISE'
                    elif not integer and max(abs(float(xa)), abs(float(xb))) < args.floor:
                        verdict = 'SMALL'
                summary[verdict] += 1
                per_invocation.setdefault((key[0], key[1]), Counter())[verdict] += 1
                if verdict in ('DIFFERS', 'PRINTED', 'NOISE', 'COUNT', 'SMALL'):
                    findings.append(dict(invocation=key[0], occurrence=key[1], line=index, verdict=verdict, first=xa, second=xb, relative=diff, text=a_line[:240]))
    total = sum(summary.values())
    print(f'invocations: {args.first}: {len(one)}, {args.second}: {len(two)}, paired: {len(one) - len(only_one)}')
    print(f'only in first: {len(only_one)}; only in second: {len(only_two)}')
    for key in only_one[:20]:
        print('   first only :', key[0], key[1])
    for key in only_two[:20]:
        print('   second only:', key[0], key[1])
    print('numbers compared: %d  ' % total + '  '.join(f'{k} {summary[k]}' for k in ('EQUAL', 'CLOSE', 'PRINTED', 'NOISE', 'SMALL', 'COUNT', 'DIFFERS', 'TIMING')))
    print(f'structural mismatches: {len(structure)}')
    for item in structure[: args.show]:
        print('  ', json.dumps(item)[:400])
    differs = [f for f in findings if f['verdict'] == 'DIFFERS']
    print(f'DIFFERS: {len(differs)}')
    for item in sorted(differs, key=lambda f: -f['relative'])[: args.show]:
        print('  rel %.3e  %s [%d] line %d: %s <-> %s | %s' % (item['relative'], item['invocation'], item['occurrence'], item['line'], item['first'], item['second'], item['text'][:150]))
    print('per invocation (only those with PRINTED or DIFFERS):')
    for (name, occurrence), counts in per_invocation.items():
        if counts['DIFFERS'] or counts['PRINTED']:
            print('  %-60s [%d] ' % (name[:60], occurrence) + '  '.join(f'{k} {counts[k]}' for k in ('EQUAL', 'CLOSE', 'PRINTED', 'NOISE', 'SMALL', 'COUNT', 'DIFFERS') if counts[k]))
    if args.json:
        with open(args.json, 'w') as out:
            json.dump(dict(summary=summary, per_invocation={f'{k[0]} [{k[1]}]': dict(v) for k, v in per_invocation.items()}, only_first=[list(k) for k in only_one], only_second=[list(k) for k in only_two], structure=structure, findings=findings), out, indent=1)
    return 1 if (differs or structure or only_one or only_two) else 0


if __name__ == '__main__':
    sys.exit(main())
