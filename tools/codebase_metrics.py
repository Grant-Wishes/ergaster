#!/usr/bin/env python3
"""Reproducible project-owned source metrics; lexical estimates, not a C parser."""
from pathlib import Path
import argparse
import collections
import json
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SUFFIXES = {'.c', '.h', '.cu', '.cuh', '.m', '.inc'}

def functions(path, source):
    # Preserve offsets while hiding comments and strings. Count top-level bodies
    # preceded by a function parameter list; macro-generated declarations can be
    # undercounted. Token size is useful for this repository's compact C style.
    stripped = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                      lambda m: re.sub(r'[^\n]', ' ', m[0]), source, flags=re.S)
    tokens = list(re.finditer(r'[A-Za-z_]\w*|&&|\|\||[^\s]', stripped))
    depth = 0
    start = None
    result = []
    for i, token in enumerate(tokens):
        t = token[0]
        if t == '{':
            if depth == 0 and i and tokens[i-1][0] == ')':
                j, nesting = i-1, 1
                while j and nesting:
                    j -= 1
                    nesting += (tokens[j][0] == ')') - (tokens[j][0] == '(')
                if j and re.fullmatch(r'[A-Za-z_]\w*', tokens[j-1][0]):
                    start = (i, tokens[j-1][0], tokens[j-1].start())
            depth += 1
        elif t == '}':
            depth -= 1
            if depth == 0 and start:
                first, name, pos = start
                body = [x[0] for x in tokens[first:i+1]]
                result.append(dict(file=str(path), name=name, line=source.count('\n', 0, pos)+1,
                                   lines=source.count('\n', pos, token.end())+1,
                                   tokens=len(body), bytes=token.end()-pos,
                                   branches=sum(x in ('if','for','while','case','&&','||','?') for x in body)))
                start = None
    return result

def measure():
    tracked = subprocess.check_output(['git','ls-files'], cwd=ROOT, text=True).splitlines()
    production = [Path(x) for x in tracked if x.startswith(('src/','include/')) and Path(x).suffix in SUFFIXES]
    tests = [Path(x) for x in tracked if x.startswith('tests/') and Path(x).suffix in SUFFIXES | {'.py'}]
    loc, sizes, funcs, fanout, fanin = collections.Counter(), [], [], {}, collections.Counter()
    for p in production:
        source = (ROOT/p).read_text()
        lines = len(source.splitlines()); loc[p.suffix] += lines
        sizes.append(dict(file=str(p), lines=lines, bytes=len(source.encode())))
        if p.suffix in ('.c','.cu','.m'): funcs += functions(p, source)
        includes = re.findall(r'^\s*#\s*include\s*"([^"]+)"', source, re.M)
        fanout[str(p)] = len(set(includes)); fanin.update(set(includes))
    symbols = {}
    for mode in ('release','cuda'):
        binary = ROOT/'build'/mode/'lab'
        if binary.exists():
            nm = subprocess.check_output(['nm','--defined-only',str(binary)],text=True)
            symbols[mode] = dict(bytes=binary.stat().st_size, defined_symbols=len(nm.splitlines()),
                                 global_text=sum(bool(re.search(r' T ', x)) for x in nm.splitlines()))
    return dict(commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
                production_files=len(production), source_header_files=sum(p.suffix!='.inc' for p in production),
                translation_units=sum(p.suffix in ('.c','.cu','.m') for p in production),
                public_headers=sum(str(p).startswith('include/') for p in production),
                physical_loc=sum(loc.values()), loc_by_suffix=dict(loc),
                test_loc=sum(len((ROOT/p).read_text().splitlines()) for p in tests),
                approximate_functions=len(funcs), largest_files=sorted(sizes,key=lambda x:x['bytes'],reverse=True)[:15],
                largest_functions=sorted(funcs,key=lambda x:x['tokens'],reverse=True)[:20],
                include_fan_in=fanin.most_common(15), include_fan_out=sorted(fanout.items(),key=lambda x:x[1],reverse=True)[:15],
                binaries=symbols)

if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path)
    args=parser.parse_args(); text=json.dumps(measure(),indent=2)+'\n'
    if args.output: args.output.write_text(text)
    else: print(text,end='')
