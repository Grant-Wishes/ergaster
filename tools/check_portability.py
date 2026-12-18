#!/usr/bin/env python3
"""Source boundary audit, not a Cocoa/Metal compilation claim."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1];errors=[]
for folder in ('src','include'):
    for p in (root/folder).rglob('*'):
        if p.suffix not in ('.c','.h','.m','.cu','.cuh'):continue
        text=p.read_text();relative=p.relative_to(root)
        if 'platform' not in relative.parts and re.search(r'^\s*#\s*(?:include|import)\s*[<"](?:X11/|GL/|Cocoa/|Metal/|sokol_)',text,re.M):errors.append(f'{relative}: native header outside boundary')
        if 'compute' not in relative.parts and re.search(r'^\s*#\s*include\s*[<"](?:cuda|cublas|cusparse)',text,re.M):errors.append(f'{relative}: CUDA header outside compute boundary')
        if p.suffix in ('.cu','.cuh') and 'compute' not in relative.parts:errors.append(f'{relative}: CUDA unit outside compute boundary')
        if '/data/lab' in text:errors.append(f'{relative}: development path in production source')
        if 'platform' not in relative.parts and 'MSG_NOSIGNAL' in text:errors.append(f'{relative}: platform send flag leaked')
assert not errors,'\n'.join(errors)
assert not list((root/'src').glob('**/*.cpp'))
print('Platform dependency/path audit PASS; native Cocoa/Metal build NOT tested')
