# CUDA numerical validation

CPU remains the scientific reference. Backend equivalence is distinct from
analytic validation and from mesh/time convergence. GPU speed does not establish
physical validity. No analytic tolerance was relaxed for this backend.

## Repeatable gates

```sh
python3 tools/validate.py       # CPU release/debug/ASan+UBSan and native UI
python3 tools/validate_cuda.py          # CUDA canonical, contracts, device checks, debug
/usr/local/cuda/bin/compute-sanitizer --tool memcheck --leak-check full --error-exitcode 99 build/cuda/test_compute_domains
make CUDA=1 build/cuda/test_cuda_launch
build/cuda/test_cuda_launch             # bounded invalid-launch error mapping
```

Ledgers and raw logs are under ignored `build/current-*`. The CUDA matrix runs the
existing structural/T10/thermal/CFD/transport canonical tests with
`LAB_TEST_COMPUTE=cuda`; this is a **test harness** selecting public execution
APIs, not a production environment override. Identical assertions remain active.

`test_compute_domains` directly compares CPU and CUDA:

| Case | Acceptance |
| --- | --- |
| T10 bracket displacement | relative field L2 < 1e-6 |
| T10 strain energy | relative delta < 1e-6 |
| Transient thermal T10 | relative temperature L2 < 1e-8; energy delta < 1e-4 J |
| 2D/3D CFD | max summed component delta < 1e-7 m/s; pressure < 1e-4 Pa; temperature < 1e-7 K |
| CFD projection | max divergence < 1e-6 /s, study pressure tolerance unchanged |
| Three-grid verification | metric abs+rel threshold 1e-9 + 1e-7*abs(CPU); same trend/criterion |
| Strong fluid/solid exchange | temperature delta < 1e-9 K; identical iteration count; transfer balance < 1e-9 J |

The deliberately short three-grid flow study reports DIVERGING/FAIR on both
backends; agreement does not turn insufficient refinement into convergence.
A separate developed 3D duct refinement (`test_compute_domains --verification`)
produces matching observed order 1.897445263, Richardson value .07368489713 m/s
and absolute GCI .0003043080893 m/s on both backends. Additional T10 Agent
verification reaches its refinement criterion. Canonical
analytic tests retain T4/T10 patch, tension, bending, gravity, thermoelastic and
modal checks, steady/transient heat, Couette, Poiseuille, cavity, 3D duct and scalar
transport. Result storage round-trips retain the backend-neutral fields.

## Failure and memory checks

Primitive tests exercise ownership, cross-context rejection, overflow, configured
memory limits, partial CUDA allocation rollback, fixed DOFs, true residuals,
nonconvergence and cancellation without publishing an iterate. CPU allocation
fault injection covers context/buffer/CSR/solver creation. Provenance mutation
checks reject every single-byte corruption, mismatched identity, truncated or
nonfinite evidence. Current archives require compute provenance; missing provenance
is rejected. An absent optional equivalence measurement remains unmeasured.

`test_cuda_launch` intentionally launches an invalid block size (no device memory
is accessed), checks the production error mapper, then proves the context remains
usable. It is separate from clean-run sanitizer cases. Strong coupling tests
force nonconvergence and verify both temperatures and CFD state roll back.

Compute Sanitizer memcheck, racecheck, initcheck and synccheck cover bounded
primitive and integrated cases. These checks are separate from CPU ASan/UBSan;
ordinary ASan does not validate device kernels. No sanitizer suppression is used.
Large release runs exercise allocation/residency up to 128³; they do not attempt
to exhaust the host's shared physical memory.

See the Phase 13 report for current completed gate results; commands here describe
the repeatable validation procedure, not a claim that an arbitrary GPU is certified.
