# Compute profiling

Start with the CPU scientific workload. The Phase 12 pre-implementation record is
[the profiling baseline](PHASE12_GPU_PROFILING_BASELINE.md). Assembly/recovery,
linear solve, CFD stages and repeated verification are measured separately.

Build release before performance work. Keep unrelated regression jobs idle during
measurement. Warm the CUDA context, repeat at least three times, and report median
end-to-end time together with problem size, FP64, solver tolerance, preconditioner,
iterations and CPU/result delta. A GPU Jacobi/CPU IC(0) comparison is a comparison
of available production paths, not identical preconditioners.

```sh
make CUDA=1 build/cuda/test_compute_domains
build/cuda/test_compute_domains --benchmark
build/cuda/test_compute_domains --cfd 128
/usr/local/cuda/bin/nvcc -std=c++17 -O2 --fmad=false -arch=native \
  tools/bench_cuda_memory.cu -o build/cuda/bench_cuda_memory
build/cuda/bench_cuda_memory
```

The benchmark prints CFD initialization, final readback, total, event interval,
transfer counters and field fingerprints. Totals include initialization/upload,
five time steps and final host refresh; comparison/probe traversal is excluded
from both solver totals. Structural totals include meshing, assembly, solve and
recovery. Small thermal transients report their complete solve time.

Optional development tools (not runtime dependencies):

```sh
nsys profile --trace=cuda --sample=none --force-overwrite=true \
  -o build/cuda/phase12-trace build/cuda/test_compute_domains --cfd 32
nsys stats build/cuda/phase12-trace.nsys-rep
ncu --set basic --launch-count 10 build/cuda/test_compute_domains --cfd 32
compute-sanitizer --tool memcheck --error-exitcode 99 build/cuda/test_compute_domains
```

Profiler permissions may be restricted by the driver. Do not reconfigure the
machine merely to collect counters. CUDA event intervals include host dispatch
and scalar synchronization gaps. Use profiler kernel summaries for active kernel
time; do not present an asynchronous host launch duration as GPU execution time.

Additional bounded runs:

```sh
make CUDA=1 build/cuda/bench_compute
build/cuda/bench_compute                  # primitive setup + 100 ops + download
build/cuda/test_compute_domains --profile # stage breakdown and 100-step heat case
build/cuda/test_compute_domains --verification # developed duct, three grids
```

The last command evaluates the unchanged Phase 11 convergence rules on CPU and
CUDA, including observed order/Richardson/GCI when justified. It is not a speed
benchmark. Primitive and memory microbenchmarks must not be substituted for the
end-to-end scientific workload tables.
