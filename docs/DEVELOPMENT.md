# Development

Ergaster uses C17, a small Makefile and vendored source dependencies. Production
physics/numerics are project-owned. Python 3 standard-library scripts provide
validation, generation and optional provider transport; they are not a GUI runtime.

## Linux builds

```sh
make -j4
make test
make debug
make sanitize
make check-portability
python3 tools/validate.py release debug sanitize
```

The matrix runs current C suites, API/provider/Agent workflows, portable golden
fixtures, generated-source checks and native Linux acceptance. Native acceptance
uses the contained Xvfb harness; reports distinguish it from headless unit tests.
Run build-mode matrices sequentially: some tests publish to shared ignored build
paths. `--resume` reuses successful checkpoints only when the recorded source/test/tool
fingerprint matches. Source changes cannot reuse stale validation evidence.

Outputs: `build/release`, `build/debug`, `build/sanitize`; matrix ledger
`build/current-validation.json` and corresponding logs. ASan and UBSan are enabled
together, and diagnostics fail the matrix even if the process returned zero.
No sanitizer suppressions are required for project-owned code.

## Definition of "done": two levels

Phase 24A made `make verify` the definition of "done" and it took five hours (three runs on the DGX: 18 298, 18 263 and 18 245 s; release 34 min, debug 147 min, sanitize 107 min), which is too long
to run during the work and for every Mac -> DGX synchronization. Phase 24B keeps the claim and splits the way to reach it into two levels. **Nothing was removed from the matrix**: the second level
runs exactly the steps of the first-generation matrix, cut into lanes that run side by side.

| level | when | what | target on the DGX |
|---|---|---|---|
| `make verify-fast` | during the work, before a commit that is meant to stay, and for every Mac -> DGX synchronization | the `-Werror` build, the complete `make test` (the CUDA build with the CUDA tests where the host has `nvcc`, the CPU suite elsewhere), the native Linux acceptance (dark theme), every workflow of `tools/validate.py` that takes seconds in release mode (all the agent and API-schema ones, the requirement and job ones), the generated-source checks | <= 30 min |
| `make verify` | **once**, at the end of a phase, on a clean tree | the complete matrix: the C suites and all the workflows in release, debug and sanitize, native acceptance in both themes, generated-source and portability checks, the ThreadSanitizer gate; in parallel lanes | <= 2 h |
| `make tsan` | whenever thread code changes (it is also a step of `make verify`) | the ThreadSanitizer gate of the asynchronous solves ([ASYNC_SOLVES.md](ASYNC_SOLVES.md)) | about 2 min |
| `make verify-sequential` | a small host | the old flow: `make test`, then `tools/validate.py --keep-going` one step after the other | about 5 h |

A phase, a fix or a review is **done** when `make verify` is green on the DGX at the commit being reported, with a clean tree (`make verify` refuses a dirty tree; `--allow-dirty` tests the working
tree and says so in its verdict, a development aid and never the claim). A change that cannot make it green is not done: either the change or the failing test is wrong, and a stale expectation is updated with a
written reason in the test, never silenced or retried (a retry or a sleep is not a fix; the intermittent `test_nonlinear_agent` was a real defect, see [AGENT_API.md](AGENT_API.md) `memory_budget_bytes`). A reduced run
(`--steps=`, `--fast`, `--workflows-only`, `--fluid-only`, one mode, `--lanes`) is a development aid and must be reported as such. A green `make test` alone is not "done": the schema digest and two workflows had been red
for a phase without anyone noticing.

### How `make verify` is cut

`tools/verify.py` runs the steps `tools/validate.py --dry-run` lists for the sequential matrix, in **lanes**; a lane is one `tools/validate.py <mode> --steps=...` in its own private copy of the commit
(`git archive HEAD`), because the steps publish to shared ignored paths (`build/*-audit.json`, `build/portable-golden.lab`, `.local/appearance.txt`, the build directory) and two of them must never run in one
tree at once. Only the native acceptance harness (the Xvfb display and its XKB directory) is shared and is serialized with a lock around each step (seconds). The lanes:

| lane | mode | steps |
|---|---|---|
| `debug-stress` | debug | `local_stress` (the end-to-end local linearized stress workflow, the longest single step of the matrix) |
| `sanitize-stress` | sanitize | `local_stress` |
| `release-stress` | release | `local_stress`, `requirement_autodesign` (the B5 agreement with AutoDesign, 17 min, release only) |
| `debug-core`, `sanitize-core` | debug, sanitize | the C suites (`make test` in that mode) |
| `debug-rest`, `sanitize-rest` | debug, sanitize | the other workflows, the AutoDesign driver, native acceptance |
| `release-all` | release | the C suites, the other workflows, the generated-source checks, native acceptance in both themes |
| `tsan` | release | `tools/tsan.py` |

The wall time cannot go below the longest lane (debug `local_stress`, about 91 minutes); everything else runs beside it. Memory is a budget, not a hope: each lane declares what it needs (the three local-stress
lanes about 14 GiB each, the sanitizer one 28) and a lane starts only when the free memory of the host covers it. **Coverage is checked, not assumed**: every step the sequential matrix lists must appear, passed, in
the ledgers of the lanes, or the run fails. `python3 tools/verify.py --plan` shows the lanes, `--lanes a,b` runs some of them, `--sequential` runs them one after the other, `--keep-lanes` keeps the trees and logs
(`tmp/verify-<time>/`, with `report.json`: the commit, the wall time and the measured seconds of every lane and step).

`tools/validate.py` reports the measured time of every step (`TIMES`) and every explicit skip (the log lines that start with `SKIP`), so a skip is counted and printed, never silent.

### On the Mac

The same two commands. They need no CUDA: `make verify-fast` runs the CPU `make test`, and the lanes use the Mac's memory (half of `hw.memsize` is the solve budget). The skips are the explicit ones
of the platform: the CUDA suites, the workflows above the memory budget (`tests/test_local_stress.py` needs a solve budget of 10.5 GiB; on a 16 GB Mac it reports a counted skip, a resource limit and not a defect), the
Xvfb harness (the Mac has its own native acceptance), and the ThreadSanitizer gate when the host has no ThreadSanitizer (the step says so; on Linux an unusable ThreadSanitizer is a failure, not a skip). This
phase was developed on the DGX: the Mac paths of `tools/verify.py` and `tools/tsan.py` are written against `run_native_macos.py` and `sysctl` but have not been run on a Mac.

What the matrix needs from a Linux host: x86_64 or aarch64 with gcc 13 (`-Werror`), the vendored sysroot for the Xvfb acceptance harness (`tools/bootstrap_platform.py`), clang 18 with its runtime for the sanitize mode
(the notes above), and memory: `tests/test_local_stress.py` needs a **solve memory budget of 10.5 GiB**, that is about 21 GiB of free memory with the default budget (half of the available memory). It checks this before it runs and
fails at once, naming the budget it found and `LAB_SOLVE_MEMORY_MB`. The DGX has 116 GiB and passes in 21 minutes in release mode (1241 s; debug 91 min, sanitize 60 min).

**Containers.** Inside a container `/proc/meminfo` and the processor count are the host's: on an x86-64 RunPod pod (3 Dec 2026) they said 430 GiB
available and 96 processors, while the container's cgroup allowed 46.6 GiB and 7.65 CPUs. Since then the product's memory budget
(`lab_available_memory_bytes`) is bounded by the headroom of the process's cgroups and the direct Cholesky's default thread count follows the
affinity mask and the cgroup CPU quota (`lab_cgroup_memory_headroom`, `lab_available_cpus`, `src/platform/posix.c`); `tools/verify.py` and
`tools/autodesign/recertify.py` size their lanes and budgets the same way (`tools/host_resources.py`). Before this, a default solve in such a
container could size itself for ten times the memory it was allowed and be killed by the kernel.

Do not run two matrices, or `make test` beside a matrix, in one tree: some tests publish to shared ignored build paths (this is why the lanes work in private copies). The XKB files of the Xvfb harness go to the
ignored `/.x/` of the repository root (the contained Xvfb binary has that path built in); the directory is expected to be empty between runs.

If `make test` fails in `test-agent-contract` because the frozen API schema digest differs, the schema changed: review `tools.list` against the change, then
`python3 tests/test_agent_schema.py build/release/labctl --freeze` and commit the digest with the change.

### Measured

| | time on the DGX | notes |
|---|---|---|
| the old `make verify` (Phase 24A, three runs of the sequential matrix) | 18 298, 18 263, 18 245 s (5 h 04 min) | release 34 min, debug 147 min, sanitize 107 min; the longest steps are `local_stress` (debug 91 min, sanitize 60 min, release 21 min) |
| `make verify-fast` (Phase 24B, clean tree, 20 cores, another 5-hour matrix running beside it) | **1 210 s (20 min 10 s)** | the C suites with CUDA 1 054 s, the 44 fast steps of `tools/validate.py` in release 156 s (the slowest: `fluid_transfer_agent` 32 s, `autodesign_pool` 21 s, native dark acceptance 19 s) |
| one lane, `release-all`, against the same steps run in sequence | 12.5 min against 33.5 min | the sequential release matrix of Phase 24A |
| `make verify` (parallel lanes  Phase 24D  clean tree  150 steps  9 lanes) | **5 579 s (93.0 min)** | PASS at `1c07e62`; the longest lane is debug `local_stress`; the lanes are in [PHASE24D_REPORT.md](PHASE24D_REPORT.md) (Phase 24C: 141 steps, 5 491 s, [PHASE24C_REPORT.md](PHASE24C_REPORT.md)) |
| `make verify` (parallel lanes  Phase 25A  clean tree  157 steps  9 lanes) | **5 589 s (93.2 min)** | PASS at `084173a`, the third complete run of the phase: the first (at `77401be`) found a compile error that only clang gives (`-Wunsequenced` in a test) and the 120 s client timeout of a three-level collapse ladder in the debug build; the second (at `9c6bb48`) passed eight lanes and failed `release-all` on `tests/test_hub.c:111`, an intermittent failure that predates the phase (27 of 150 runs at `89ab7d4` under load); the lane passed alone on the same commit. Details in [PHASE25A_REPORT.md](PHASE25A_REPORT.md) |

The slowest steps decide what is in the fast level: `autodesign_driver`, `local_stress` and `requirement_autodesign` (the B5 agreement with AutoDesign, 17 minutes, release only) are the three
`SLOW_WORKFLOWS` of `tools/validate.py` and stay out of `--fast`; every other workflow takes under 35 s in release.

## Optional CUDA

```sh
make CUDA=1 -j4
make CUDA=1 test-cuda
python3 tools/validate_cuda.py
```

`CUDA_HOME`, `NVCC`, `CUDA_ARCH` and `NVCCFLAGS` are overrideable. CPU builds do not
invoke nvcc or link CUDA. CUDA files use a C-compatible boundary; the application
remains C17. Scientific CUDA uses FP64 and CPU-equivalence thresholds. Device
memory validation uses compute-sanitizer separately from CPU ASan/UBSan. The CUDA
matrix runs canonical fields, refinement, error paths, device checkers, debug and
native acceptance. See [compute backends](COMPUTE_BACKENDS.md),
[CUDA backend](CUDA_BACKEND.md), and [GPU validation](GPU_VALIDATION.md).

## macOS

Native Apple Silicon builds use Command Line Tools plus vendored dependencies:

```sh
sh tools/validate_macos.sh
```

Objective-C stays in platform sources; Metal graphics remains independent of CUDA
compute. `tools/validate_macos.sh` verifies Darwin/arm64, cleans, then runs the
same complete current matrix as Linux with the real Cocoa/Metal harness. Release
acceptance covers Dark, Light and System; debug and ASan+UBSan cover Dark.
The ledger is `build/current-macos-validation.json`; logs use `current-macos-*`.
Phase 16 records native Apple M4 validation. See
[MACOS.md](MACOS.md) for prerequisites and native interaction checks.

## Editing and ownership

Start with the [source map](ARCHITECTURE.md). Public contracts live in `include/lab`;
implementation headers stay beside their modules. `src/app/app.h` is internal UI
state, not an embedding API. A borrowed project view expires at any successful
edit/history/load. Persistent edits use Command Core; runtime/derived buffers have
one explicit owner. Cleanup must accept partial initialization. User input errors
return structured statuses, not assertions.

Keep mathematical specialization where needed: dense MNA, nonsymmetric sparse
MNA, SPD CG, T4/T10 integration and 2D/3D MAC layouts are not interchangeable.
Refactors must preserve accumulation order where possible and existing analytic,
refinement and CPU/CUDA tolerances. Do not weaken scientific gates to pass a change.
For performance claims use release builds, matched settings, warmups/repeats and
end-to-end time including transfers. Benchmarks live in `tests/bench_*.c`.

Domain wire catalogs live in `tools/generate_*_records.py`; one small
`record_codegen.py` emits committed explicit serializers and API field metadata.
Run each generator after catalog edits, then its `--check` mode. Normal builds
remain offline. Shader generation uses `tools/generate_shaders.py` similarly.
Registry changes require reviewing `tests/fixtures/agent/api-v2-requests.json`
and freezing the one current digest with:

```sh
python3 tests/test_agent_schema.py build/release/labctl --freeze
```

No historical APIs/formats are retained. See [compatibility policy](COMPATIBILITY_POLICY.md).
Current-format malformed-input tests, rollback/allocation tests, immutable result
checks and scientific golden references remain mandatory. Old files need only be
safely rejected. Historical phase reports are records, not current contracts.

`tools/codebase_metrics.py --output build/metrics.json` reports tracked project
source sizes, lexical function estimates, include coupling and binary symbols.
Its token/branch metrics are heuristics, not compiler cyclomatic complexity.
Dependencies/licenses are listed in [DEPENDENCIES.md](DEPENDENCIES.md).

## Advanced structural validation

Use `make test-plasticity test-nonlinear test-radiation test-nonlinear-failures`
and `python3 tests/test_nonlinear_agent.py build/release/labctl` for focused checks.
`python3 tools/validate.py release --workflows-only` rebuilds the application and
repeats Python/native checks after an already completed C matrix; it is not a
replacement for the full regression command.

`test_nonlinear --focused` omits the longer elastica refinement only; the normal
full suite includes it. `test_nonlinear --benchmark <mesh-size-metres>` measures a
T10 J2 axial load path. It is a bounded numerical benchmark, not a performance
claim for arbitrary plastic-contact structures. Full Linux/CUDA validation remains
`tools/validate.py` and `tools/validate_cuda.py`. Native Mac CPU results are
recorded in `PHASE16_MACOS_PRODUCT_INTEGRATION_REPORT.md`.

## Advanced-fluid development checks

`make test-sst test-compressible test-fluid-transfer test-fluid-failures` runs
bounded reference and failure tests. The long SST channel commands and exact
reference are in `TURBULENCE_RANS.md`. Run
`python3 tests/test_advanced_fluid_agent.py build/release/labctl --full` for the
converged cooling comparison. Short smoke tests do not replace those long runs.
`make build/release/bench_advanced_fluid` builds the CPU throughput harness:
arguments are grid side, model (1 SST, 2 Euler), measured steps. It warms up two
steps and reports setup separately. A throughput cavity is not a converged RANS
validation. SST pressure PCG can run on CUDA FP64; Euler stays CPU. Existing CUDA canonical
checks remain mandatory. The current project format is LAB 20 (LAB 21 with dynamics or
phase-change records), with no migration chain.

Long Phase15 scientific checks (release; separate from short regression):

```sh
build/release/test_sst --refinement
python3 tools/validation/sst_profile_compare.py
build/release/test_sst 128 150 0 reference
python3 tests/test_advanced_fluid_agent.py build/release/labctl --full
```

The first records 128/192/256 wall-normal refinement. The thermal reference uses
Re_tau=180, Pr=.71 and a published CTD correlation. Agent acceptance derives an
isothermal-solid equilibrium only from the constant-property CFD heat-transfer
response; it does not claim bidirectional spatial CHT. Long checks take minutes
to tens of minutes because wall-resolved momentum diffusion remains explicit.

On the Phase15 DGX, GCC 13 ASan fake-stack allocation made the long driven-duct
Agent workflow impractically slow. The complete final sanitizer matrix uses
Clang 18 with its matching compiler-rt, with stack-use-after-return detection
explicitly enabled (no suppression):

```sh
CC=clang ASAN_OPTIONS=detect_stack_use_after_return=1 UBSAN_OPTIONS=halt_on_error=1 python3 tools/validate.py sanitize
```

Since Phase 24A `tools/validate.py` selects this configuration itself in the sanitize mode, so that
`make verify` runs it without environment recipes: `CC` from the environment if set; otherwise `clang`
if it can link the sanitizers (macOS, or a host with compiler-rt); otherwise `clang` with the extracted
runtime (`clang -resource-dir=tmp/clang-runtime/root/usr/lib/llvm-18/lib/clang/18 -isystem /usr/lib/llvm-18/lib/clang/18/include`,
the DGX); only if none of them works the default compiler, with a loud warning. `ASAN_OPTIONS` defaults to
`detect_stack_use_after_return=1` and `UBSAN_OPTIONS` to `halt_on_error=1`; the first line of the sanitize
part of the log (`SANITIZE compiler: ...`) says what was used. Measured on the DGX (Phase 24A): one CFD step
of the driven-duct workflow takes 31 ms with Clang 18 and 12.6 s with GCC 13 (`FakeStack::Allocate`; 390
times faster with `detect_stack_use_after_return=0`, which is not an option: it is a weaker check), so the
GCC build of that workflow cannot finish inside its 3600 s session budget (`CFD session timeout`).
`make sanitize` (C suites only, `CC=cc`) is a quick developer check and is not the sanitizer matrix. `make` cannot know that the compiler changed, so `validate.py` records the toolchain
of every build directory (`build/<mode>/.toolchain`) and rebuilds from scratch when it differs (and always for an unmarked `build/sanitize`): a single GCC object of the CFD solver left in a Clang build
made a CFD step 6.8 s instead of 31 ms.

Clang's matching AArch64 sanitizer runtime must be available. The Phase15 report
records the locally extracted validation-only package used on this host (it lives in the ignored
`tmp/clang-runtime/`, which a fresh clone does not have: recreate it as the Phase15 report says); no
system package or production dependency was installed. The transfer acceptance
uses four immutable 500-step continuations and an explicit 3600 s session budget;
it retains the same total physical steps, grid and scientific assertions.

## Beam/shell development checks

Run `make test-reduced-elements test-reduced-structural test-reduced-failures` and
`python3 tests/test_reduced_agent.py build/release/labctl`. Optional CUDA equivalence is
`make CUDA=1 test-reduced-compute`. All new scratch goes under `tmp/phase18`.
Keep constitutive/element equations independent of the shared execution backend. Changes
must preserve canonical error tolerances, physical eigen residuals and unsupported-model
rejection. New persistent records use the current format only (LAB 20, or LAB 21 with
dynamics or phase-change records; see [PROJECT_FORMAT.md](PROJECT_FORMAT.md)); do not add migration chains.

Bounded performance and device checks (release, discovery excluded from the internal timer):

```sh
make CUDA=1 build/cuda/test_reduced_compute
build/cuda/test_reduced_compute .0022 cpu 0
build/cuda/test_reduced_compute .0022 cuda 0
build/cuda/test_reduced_compute .00025 cpu 1 1
compute-sanitizer --tool memcheck --error-exitcode 99 build/cuda/test_reduced_compute --check
```

Arguments are requested size in metres, backend (`cpu`, `cuda`, `auto`), study type
(0 static, 1 modal, 3 buckling), and optional representation (1 beam, default 2 shell). The beam buckling benchmark
uses axial compression; shell buckling uses the transverse reference load.
Use multiple release repeats and include process/device initialization separately.
`--check` runs bounded CPU/CUDA static/modal/buckling comparisons for both representations;
repeat it with racecheck, initcheck and synccheck. This does not replace the current
full CPU regression or CPU ASan/UBSan matrix. The observed Phase 18 campaign and remaining
certification gates are recorded in `PHASE18_BEAM_SHELL_BUCKLING_REPORT.md`.

## Phase 19 verification checks

```sh
make test-shell-verification test-mode-tracking test-reduced-failures test-verification
python3 tests/test_fidelity_agent.py build/release/labctl     # Beam/Shell/T10 classified comparison, regions, deadlines
python3 tests/test_open_section_agent.py build/release/labctl # I and channel: declared idealization, Vlasov twist, shape-paired modes
python3 tests/test_autodesign.py build/release/labctl           # evidence-chain certification, discrepancy policy
build/release/test_mode_tracking --benchmark                    # mode correlation overhead against the buckling solve
python3 tools/autodesign/fidelity_report.py --family box --design '{"W":51.8963,"H":59.7784,"tw":1.41402,"tf":1.6367}' --out tmp/b.json
python3 tools/autodesign/bench_phase19.py --exe build/cuda/labctl --out tmp/measurements.json
python3 tools/autodesign/open_section_matrix.py --exe build/cuda/labctl --out tmp/matrix.json   # deterministic Beam/Shell matrix of I and channel sections
python3 tools/autodesign/calibrate_f2.py --exe build/cuda/labctl --out tmp/f2-calibration.json    # F2 error bands against the finest static shell level
python3 tools/autodesign/mini_campaign.py --exe build/cuda/labctl --out tmp/phase20/campaign --budget 2700   # bounded, never a full campaign
```

## Phase 21 checks (AutoDesign campaign hardening)

```sh
python3 tests/test_autodesign_campaign.py                       # offline: dominance A-G, fronts, evidence precedence, atomic persistence, study cache, budget model, robust statement, fixtures
python3 tests/test_autodesign_driver.py build/release/labctl    # the real driver on the real API (studies stubbed): every stage, restart is free, interrupted run resumes (~2 min)
python3 tests/test_autodesign_pool.py build/cuda/labctl         # host pool: session recycling, SIGKILL of a worker, cooperative cancellation, GPU slot limit, no process left
python3 tools/autodesign/autodesign.py run --profile bounded --budget 3600 --out tmp/campaign --exe build/cuda/labctl   # the bounded integration campaign (about an hour); resumes if interrupted
python3 tools/autodesign/autodesign.py run --stages fixtures --families box,ibeam,channel --out tmp/fixtures --exe build/cuda/labctl   # the Phase 20 regression candidates through the campaign path
python3 tools/autodesign/compare_campaigns.py --a tmp/campaign --b tmp/replay --out tmp/replay.json   # replay / resume equivalence
python3 tools/autodesign/holdout_f2.py analyze --measure docs/evidence/phase21-holdout.json --out tmp/analysis.json   # F2 bands against held-out designs
```
The three Python suites above are part of `tools/validate.py`. No full campaign is started by any of them.

`test_shell_verification` covers the shell sign/frame conventions, raw versus recovered values, the nominal support
stress, singularity classification of the support and of a point load, region statistics, definition validation and the
`LABVER04` roundtrip with rejected mutations. `test_mode_tracking` covers synthetic permuted/signed/noisy modes,
rotated eigenbases inside a cluster, ambiguity, reciprocity, lost modes, the a/b = 1.42 plate whose lowest mode changes order under refinement and the near-degenerate plates a/b = √6, 2.42, 2.47.
`test_open_section` validates the shear centre, warping constant, Vlasov torsion roots and the coupled bending-torsion estimate of the I and channel sections against an independent derivation; `tests/test_open_section_agent.py` compares
Beam, Shell and T10 of open sections through the API (declared idealization, Vlasov twist, shape-paired modes, negative controls).
`test_reduced_failures` injects allocation failures into every new evidence function and into a whole tracked-mode refinement
study. Run the build matrices sequentially: several tests publish to shared ignored build paths.

## Phase 23E checks (certification truth)

```sh
python3 tests/test_local_verification.py                         # the four states of a design from the global chain and the two local zones, every combination
python3 tests/test_local_stress.py build/release/labctl          # SCL positions, verdicts, zone aggregation, transfer gate, one real zone (Phase 23G: minutes on the GPU, up to an hour on the CPU)
python3 tests/test_autodesign.py build/release/labctl            # includes the FAIL branch of a non-converged stress series and the design states of certify(local=...)
build/release/test_scl                                           # exact SCL integration against closed forms on synthetic affine fields (in `make test`)
make test-scl-validation                                         # real T10 solves: uniform tension, cantilever bending and shear, combined, singular clamp, sampling independence (about 4 minutes, not in `make test`)
build/release/test_ldlt_production                               # the production LDLT solves use two refinement steps (ld --wrap), in `make test-nonlinear-shell`
python3 tools/autodesign/cluster_window_study.py --exe build/cuda/labctl --out tmp/gaps.json   # adjacent buckling-eigenvalue gaps of the canonical designs (A3)
python3 tools/autodesign/recertify.py --exe build/cuda/labctl --out tmp/audit --designs box-291f30f1 ibeam-22be8333 ibeam-f77f7cc9 box139   # re-audit of historical certificates (hours)
```
## Phase 23F checks (graded thin-wall local mesh)

```sh
build/release/test_thin_wall                                     # tensor-grid sweep: conforming, deterministic, orthoscheme quality, layers, stations, rejections, controls persisted, memory budget (in `make test`)
build/release/test_stress_classification                         # unequal refinement ratios and the local resolution: convergent, oscillating, singular, logarithmic, noisy, four-level series (in `make test`)
make test-scl-validation                                         # now on the thin-wall meshes: cantilever, singular clamp nu 0 and 0.3 (width average 0.43 % at 24 layers), section equilibrium at the clamp (about 15 minutes, not in `make test`)
python3 tests/test_local_stress.py build/release/labctl          # includes one real zone on the 2/3/4/6-layer ladder (a few minutes on the CPU)
make test-local-certification                                    # the Box / I-beam / Channel global->local acceptance suite; the local levels are the thin-wall meshes (`--legacy-meshes` for the Phase 23C sizes), hours on the CPU
LAB_SOLVE_MEMORY_MB=8192 python3 tools/autodesign/recertify.py --exe build/cuda/labctl --out tmp/audit-23f --designs box-291f30f1 ibeam-22be8333 ibeam-f77f7cc9 box139   # the 23F re-audit
```

## Phase 23G checks (bounds on non-uniform ladders, nodal-force components, element quality)

```sh
python3 tests/test_richardson_bounds.py --report out.json        # gate A2: 24,132 deterministic synthetic series, zero bounds that miss the limit, zero bounds on divergent series, the utility (seconds)
build/release/test_plane_nodal                                   # nodal-force traction on conforming planes: patch test 1e-11, cantilever, identity at round-off, quality near the lines (in `make test`)
build/release/test_thin_wall                                     # also the quality rule: scaled Jacobian >= 0.2 near the lines and >= 0.02 everywhere (in `make test`)
make test-scl-validation                                         # B4 on the Phase 23G meshes, with the nodal variant (clamp face and 1 t inside: shear width average 0.5 %, identity 1e-9; about 1.5 hours; SCL_VALIDATION_ONLY=ABDE runs some parts only)
LAB_TEST_COMPUTE=cuda python3 tests/run_phase23c.py build/cuda tmp/phase23c-acceptance-gpu   # the global->local acceptance suite on the GPU (the CPU run is `make test-local-certification`)
LAB_SOLVE_MEMORY_MB=60000 python3 tools/autodesign/recertify.py --exe build/cuda/labctl --out tmp/audit-23g --designs box-291f30f1 ibeam-22be8333 ibeam-f77f7cc9 box139 --parallel 2   # the 23G re-audit (about 6 hours on one GPU, up to 15 GiB resident per zone solve)
```

The AutoDesign Python tests are not part of `make test`; `tools/validate.py` runs them.

## Phase 25A checks (plasticity in the shell, collapse load factor)

```sh
make test-shell-plastic                                          # B1: the J2 plane-stress point against the closed forms, the consistent tangent against central differences (in `make test`)
make test-nonlinear-shell-plastic                                # the element (elastic equivalence, tangent, potential), B2 the cantilever strip, B4 the strut with arc length (in `make test`, a few minutes)
make test-collapse                                               # the collapse of a path, the verdict logic, the container round trip (in `make test`)
build/release/test_nonlinear_shell_plastic bench                 # the cost of the layered element against the elastic one (A7), 5 to 41 layers, in the elastic range and fully yielded
make test-shell-solid                                            # B3: the shell against the T10 solid with the J2 of Phase 22 (a solid of 3000 elements, about 7 minutes, not in `make test` and not in `make verify`)
python3 tests/test_plastic_shell_agent.py build/release/labctl   # the plastic shell, the collapse ladder and its requirement through the API
build/release/test_demo_hashes [examples/nonlinear-arc-length-demo-25a.lab]   # the saved runs of the demo carry the hashes recomputed from the project (Phase 25A, 0.4)
python3 tests/test_demo_25a.py build/release/labctl              # the Phase 25A demo project answers from its result store: 1.44 mm meets buckling and fails collapse (in `make test`)
python3 tools/box_collapse_explore.py lateral 1.4 10          # one elastoplastic arc-length solve of the Box on a copy of the demo (case, wall mm, mesh mm [, hardening GPa, target, layers]): collapse event and load factor, first yield, where the plastic zone is (25 s)
python3 examples/nonlinear-arc-length-demo.py --phase25a         # builds examples/nonlinear-arc-length-demo-25a.lab from the demo (guided axial case, collapse studies, tasks, results); hours, see the header of the script
```

The results of the Box exploration (collapse load factors and first yield by wall and mesh) are in [PHASE25A_REPORT.md](PHASE25A_REPORT.md); what comes next is in [PHASE25A_HANDOFF.md](PHASE25A_HANDOFF.md).
