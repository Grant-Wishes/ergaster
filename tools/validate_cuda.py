#!/usr/bin/env python3
"""Native optional CUDA regression; never substitutes for CPU sanitizers."""
from pathlib import Path
import subprocess,os,time,json,sys
root=Path(__file__).resolve().parents[1];os.chdir(root)
env=dict(os.environ,TMPDIR=str(root/'tmp'),PYTHONDONTWRITEBYTECODE='1',LAB_STATE_DIR=str(root/'.local'),LAB_RESOURCE_DIR=str(root))
focused="--hardening" in sys.argv
prefix="current-cuda-hardening" if focused else "current-cuda"
records=[]
def run(label,args,extra=None):
 path=root/'build'/(prefix+'-'+label+'.log');start=time.monotonic()
 print('START '+label,flush=True)
 with path.open('w') as log:r=subprocess.run(args,env=dict(env,**(extra or {})),stdout=log,stderr=subprocess.STDOUT)
 records.append(dict(label=label,passed=r.returncode==0,seconds=time.monotonic()-start,log=str(path.relative_to(root))))
 (root/('build/'+prefix+'-validation.json')).write_text(json.dumps(records,indent=2)+'\n')
 print(('PASS ' if not r.returncode else 'FAIL ')+label,flush=True)
 if r.returncode:sys.exit('Inspect '+str(path))
run('build',['make','CUDA=1','-j4','all','test-cuda','test-compute-failures','build/cuda/test_cuda_launch','build/cuda/test_sst_cuda']+['build/cuda/test_'+x for x in ('spd','structural','t10','boundary_submodel','submodel_closure','submodel_transfer','thermal_fem','cfd','cfd3','cfd_validation','transport_accuracy')])
for name in (() if focused else ('spd','structural','t10','boundary_submodel','submodel_closure','submodel_transfer','thermal_fem','cfd','cfd3','cfd_validation','transport_accuracy')):
 run(name,['build/cuda/test_'+name],{'LAB_TEST_COMPUTE':'cuda'})
run('sst-equivalence',['build/cuda/test_sst_cuda'])
run('invalid-launch',['build/cuda/test_cuda_launch'])
run('refinement',['build/cuda/test_compute_domains','--verification'])
run('agent',[sys.executable,'tests/test_compute_agent.py','build/cuda/labctl','--cuda'])
for checker in ('memcheck','racecheck','initcheck','synccheck'):
 for name in ('spd','compute','compute_domains','sst_cuda'):
  run(checker+'-'+name,['/usr/local/cuda/bin/compute-sanitizer','--tool',checker,'--error-exitcode','99','build/cuda/test_'+name])
flags='-std=c17 -O0 -g3 -Wall -Wextra -Wpedantic -Werror'
run('debug-build',['make','CUDA=1','BUILD=build/cuda-debug','CFLAGS='+flags,'NVCCFLAGS=-std=c++17 -O0 -G -g --fmad=false','-j4','all','test-cuda'])
run('debug-agent',[sys.executable,'tests/test_compute_agent.py','build/cuda-debug/labctl','--cuda'])
for theme in ('dark','light'):
 appearance=root/'.local/appearance.txt';previous=appearance.read_bytes() if appearance.exists() else None
 try:
  appearance.write_text(theme.capitalize()+'\n')
  for name in ('study','fluid'):
   run('native-'+theme+'-'+name,[sys.executable,'tools/run_acceptance.py','build/cuda/lab','--'+name+'-acceptance'],{'LAB_ACCEPTANCE_COMPUTE':'cuda'})
 finally:
  if previous is None:appearance.unlink(missing_ok=True)
  else:appearance.write_bytes(previous)
print('PASS native CUDA matrix; CPU ASan/UBSan validated separately',flush=True)
