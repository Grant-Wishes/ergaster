# Phase 13 — codebase simplification

Phase 13 is complete on Linux ARM64/DGX. Current CPU and CUDA validation passed.
The compatibility floor is project format 9 and Engineering API v2 only.

## Baseline and audit

Accepted baseline: main `82af5b147dcd5fb409a596a3a72bed811767e135`.
The repository was clean before edits. [Audit](PHASE13_CODEBASE_AUDIT.md) and
[baseline metrics](metrics/phase13-before.json) were committed first as `6f6378e`.
Project-owned code, public headers, ownership, commands, persistence, numerical
backends, UI, platform, build rules and validation workflows were inspected.
No scientific model or tolerance change was planned or made.

The baseline contained 205 production files (189 excluding generated includes),
128 translation units, 46 public headers, 17,577 physical production lines and
approximately 1,207 lexical function definitions. Test source had 2,760 lines.
The largest function was structural `solve_impl`, 6,205 lexical tokens. Compact
formatting makes physical LOC a weak complexity measure; token/byte estimates
and actual ownership changes are reported alongside it.

## Compatibility reset and persistence

Only project format **LAB 9** is supported. The redundant document/operation/
container version triple and eight-way migration dispatch are gone. Current
records require all fields; old structural-study, thermal-settings, fluid-study,
fluid-boundary and simulation arities are no longer accepted. Collider records
now reject three previously accepted but ignored trailing values.

Only experiment metadata 6 is supported. Historical versions 1–5 and conditional
model/channel decoders were deleted. Structural/CFD binary payloads retain their
current version 2 layout; version 1 readers, synthesized old results, legacy
warning bits, old-manifest fingerprint helpers and legacy provenance fallback
were removed. Current result archives require the current project snapshot and
explicit compute provenance. Missing optional equivalence remains *unmeasured*,
not fabricated evidence.

Unsupported projects/results return structured format errors. Current malformed
records, nonfinite fields, checksum failures and stale identities remain failures.
Atomic save, writer locks, immutable publication and rollback are preserved.
No cache migration existed to retain: stale derived identities regenerate.
Canonical portable fixtures were rewritten to current records once; no migration
utility or second compatibility implementation ships.

Five existing field-catalog generators now use one small explicit record emitter.
Catalogs still declare each physical field/type/unit. Committed C remains readable
and normal builds remain offline. FEM/CFD share checked little-endian word/
binary64 checksum streaming, with explicit domain payloads and bounded allocation.

## Dead code, module structure and public API

Deleted compatibility-only readers, legacy warning branches/flags, two old binary
fixture trees, per-phase API schema hashes, historical migration-only tests,
FEM sparse macro aliases and a pass-through three-component pattern wrapper.
Obsolete per-phase validation runners were replaced by one current matrix.
No commented-out implementation or new compatibility adapter remains.

`LabSparse` is the actual shared CSR type; FEM no longer pretends to own a second
sparse implementation. `LabSparseExecution` moved to the private numerical bridge.
Application state moved from public `include/lab/app.h` to `src/app/app.h`.
Project revision belongs to the core public contract instead of requiring CAD.
Three small internal headers express real shared ownership/selection/encoding
boundaries; no generic resource manager or physics framework was introduced.

## Ownership, lifetime and Command Core

One `publish_candidate` transition owns history allocation, candidate transfer,
revision update, redo release and history trimming for edits and Agent drafts.
Failure leaves the candidate/editor intact; the caller frees it or rolls back the
active transaction. Stable-ID high-water behavior and one-entry draft undo remain.
Entity mutation reuses the existing typed ID index instead of scanning the entity
table. Borrowed views and owned runtime snapshots remain distinct.

Partial initialization cleanup retains explicit owners. Binary streams borrow
FILE handles and have sticky failure; callers retain sync/close/publication duties.
The private sparse execution object borrows matrix/mask and owns device children
and context. No authoritative state was moved into a cache or GPU buffer.

## Engineering API and Agent boundary

Only **Engineering API v2** is accepted; there is no v1 adapter. The registry has
214 tools. Ten former names collapse to canonical inspection/status/run calls,
reducing the registry by nine entries. API consumers, labctl, UI and examples use
current names. One complete current schema digest replaces per-phase digests;
15 request cases include explicit obsolete-version/name rejection.

Tool error catalogs now use the central structured-code names. Full discovery
metadata remains available. Provider prompts receive a compact projection of
canonical name/description/input-schema/read-only fields; they no longer repeat
output schemas/error catalogs for every tool. This fixed a context-capacity
failure found by the full release run without increasing buffer limits or
introducing provider-specific schemas. The permitted tool-array encoding drops
from 203,868 bytes in the accepted baseline to 93,682 bytes (54.0% smaller);
this measures JSON tool context, not model latency or token cost.

Permissions, sessions/budgets/cancellation, review barrier, redaction, private
Unix socket/stdio transport, Command Core mutations and no unrestricted shell
remain intact. No cloud credential or model was requested/downloaded.

## Numerical infrastructure, FEM and thermal

Removed FEM aliases around shared CSR/CG. Structural element assembly and raw
stress recovery are separate functions from execution orchestration, without
changing accumulation order, constitutive equations, quadrature or tolerances.
Structural and thermal FEM share one semantic facet-selection predicate.
T4/T10, consistent/lumped mass choices, modal residual checks, spatial thermal
mapping and raw/recovered result separation remain unchanged.

Lumped thermal networks and spatial FEM retain different physical models.
Their solver/coupling semantics were not collapsed for superficial similarity.
No new generic matrix/container framework or external numerical dependency was
added. NumericalEvidence/refinement/conservation remain independent of UI.

## Electronics, rigid body, fluid/CFD and multiphysics

Dense small MNA and sparse GMRES/ILU remain distinct useful execution strategies;
device stamping, nonlinear damping, integration and oracle tolerances are unchanged.
Rigid-body contact/integration/substepping equations are unchanged. Misleading
“legacy” naming for the still-supported analytic Box representation was removed.

Hydraulic equations and 2D/3D MAC staggering remain specialized. The cleanup
simplifies current result encoding rather than forcing unlike layouts into one
solver. Strong coupling retains its domain exchanges, trial rollback, relaxation
and residual criteria. Scientific tests cover these unchanged paths.

## CPU/CUDA

Shared model assembly/recovery and the private sparse execution bridge remain
above backend-specific execution. CUDA kernels, FP64, AUTO thresholds and CPU
reference tolerances are unchanged. No CUDA type leaked into generic public
contracts. Current provenance is required rather than guessing the backend from
missing metadata. CPU-only builds and macOS platform isolation remain mandatory.

## UI, renderer and platform

No visual redesign. Fonts, icons, design tokens, themes, workspace logic and
scientific rendering remain shared. Application-only state is now internal.
Linux/macOS services and actual Cocoa/Metal source remain intact; no native Mac
validation or transfer cycle was performed. No speculative replacement backend
or OS framework was added.

## Build and test suite

One application source list feeds native GUI and headless UI tests. Test and
benchmark link rules are grouped by real dependencies (core, UI, fault-injected),
removing repeated recipes without changing compiler flags or CUDA optionality.
The Makefile shrank from 24,315 to 15,945 bytes.

One current Linux matrix replaces four historical copies. Checkpoints carry a
source/test/tool/example fingerprint so resume cannot silently reuse stale passes.
Old-format tests are replaced by safe rejection/current-format robustness. All
analytic/convergence/fault/CPU-CUDA golden tolerances remain unchanged. Provider
contract tests use synthetic local HTTP/process fixtures; ngspice stays an
optional development-only oracle.

## Performance, scientific regression and validation

The complete current C suites reproduced T10 cantilever relative error 0.00113336413
and refined modal relative error 0.00183275275. These are 0.113336% and 0.183275%,
matching the accepted scientific baseline without relaxed thresholds.

The local ngspice 42 oracle passed 85 supported circuit/time-sample comparisons.
The expanded worst voltage difference was 2.77960104e-4 V (RLC Backward Euler);
the large resistive circuit difference was 3.33399974e-13 V and the 80-diode
network difference 1.87677709e-7 V. Existing thresholds were retained. This is
validation-only; no ngspice dependency enters production.

Focused failure testing passed 380 structural allocation points plus 128 binary
mutations, 123 fluid allocation points plus 128 mutations, and 492 numerical
allocation points. Current API/schema/security, immutable experiments, draft
publication and fault rollback remain covered by the full matrix. The portable
Unicode golden project retains 130 channels/21 samples and its original scalar
tolerances (0.002 relative / 1e-5 absolute).

### CPU validation completed

All **73 current CPU gates passed**: 54 C executables in each of release, debug
and combined ASan/UBSan builds; ten Python workflows in each mode; 32 native
acceptance invocations; eight portability/vendor/generated-artifact checks.
The C-suite wall times were 345.7 s release, 1,443.1 s debug and 3,865.1 s
sanitizer. No sanitizer suppressions or scientific tolerance changes were added.

Native acceptance uses the real Sokol/X11 application under the existing
Xvfb/llvmpipe harness: all eight acceptance families in release Dark/Light and
in debug/sanitizer Dark. This is not a physical-display visual review or native
Mac validation. Fonts/icons/vendor integrity and platform boundary checks pass.

A current controller-model-version rejection assertion was restored after the
long debug/sanitizer runner started. Focused release/debug reruns passed, and the
full sanitizer run includes it. The only later tool change was a docstring's API
version label. Recorded startup fingerprints were not rewritten to hide this.

### CUDA validation completed

All **25 CUDA gates passed**, including canonical structural/T10/thermal/2D and
3D CFD/transport cases, bounded invalid-launch handling, Agent backend selection,
refinement, CUDA debug and four native Dark/Light structural/fluid invocations.
Compute Sanitizer **memcheck, racecheck, initcheck and synccheck** each passed
primitive and integrated cases with zero reported errors. Device checking is
separate from CPU ASan/UBSan. Runtime cleanup/failure/cancellation gates passed.

FP64 and the accepted CPU/CUDA tolerances are unchanged. Canonical bracket
relative displacement/energy tolerances remain 1e-6; transient thermal temperature
L2 1e-8 and energy difference 1e-4 J; CFD velocity component delta 1e-7 m/s,
pressure 1e-4 Pa, temperature 1e-7 K and divergence 1e-6 /s.

The developed GPU three-grid study matches CPU observed order **1.89744526297**,
Richardson value **0.0736848971255 m/s** and absolute GCI
**0.000304308089287 m/s**. The deliberately short study still reports
DIVERGING/FAIR on both backends (metric delta 1.77879e-13); equivalence is not
misrepresented as physical convergence. Strong CPU/CUDA coupling gives the same
386.828627252 K solid temperature, 60 iterations and 7.1054e-14 J transfer residual.

No dedicated Mac validation was performed. CUDA-free public interfaces and
platform boundary checks passed; existing macOS source remains intact.

## Before/after source metrics

Measurements exclude vendored code and ignored build products. Function counts
and token sizes are lexical estimates, not a compiler AST or certified complexity
metric. [Before](metrics/phase13-before.json) / [after](metrics/phase13-after.json)
include largest modules and include fan-in/fan-out.

| Measure | Accepted Phase12 | Phase13 |
|---|---:|---:|
| Production physical LOC | 17,577 | 17,608 |
| Production source/header files (excluding `.inc`) | 189 | 192 |
| Production files including `.inc` | 205 | 208 |
| Production translation units | 128 | 128 |
| Public headers | 46 | 45 |
| Approximate functions | 1,207 | 1,201 |
| Largest function, lexical tokens | 6,205 (`solve_impl`) | 4,952 (Agent dispatch) |
| Structural `solve_impl`, lexical tokens | 6,205 | 3,480 |
| Test source LOC | 2,760 | 2,763 |
| Production source bytes | 1,454,385 | 1,450,774 |
| Test source bytes | 429,897 | 423,007 |
| Tooling bytes | 87,996 | 69,147 |
| Makefile bytes | 24,315 | 15,945 |

The three net new files are private shared contracts, not production translation
units. The largest solver split has distinct assembly/recovery responsibilities;
its branch-count proxy fell from 158 to 104. Test LOC includes explicit rejection
and current model-version coverage in place of obsolete migration cases. The
restored controller-model rejection also passed focused release/debug reruns.

## Build, size and representative performance

The fresh CPU build used `CUDA=0` with deliberately nonexistent `NVCC` and
`CUDA_HOME` paths; it succeeded and has no `libcudart` dynamic dependency.
CUDA release/debug builds also passed. Strong warning flags remain active.
Host: Linux ARM64, NVIDIA GB10 (compute capability 12.1), driver 580.178.04,
CUDA/nvcc 13.0 (V13.0.88). No toolchain or model installation was performed.

| Measure | Before | After |
|---|---:|---:|
| Fresh CPU release build (`-j4`) | 6.807 s | 6.958 s |
| Fresh CUDA release build (`-j4`) | 7.277 s | 7.436 s |
| CPU unstripped release binary | 6,668,880 B | 6,812,920 B |
| CUDA unstripped release binary | 7,260,160 B | 7,404,056 B |
| CPU text / data / BSS | 1,490,650 / 42,232 / 43,512 B | 1,514,970 / 41,992 / 43,512 B |
| Defined CPU / CUDA symbols | 2,060 / 2,171 | 2,057 / 2,166 |
| Global text CPU / CUDA symbols | 1,079 / 1,091 | 1,078 / 1,090 |
| Numerics workload (T10 through 94,503 DOF + spatial heat) | 45.438 s | 46.774 s |
| Electrical dense/sparse workload | 0.1563 s | 0.1572 s |
| Mechanics workload | 1.980 s | 1.978 s |
| Networks + 2D CFD + cooling workload | 7.761 s | 7.793 s |
| Lumped/coupled thermal workload | 0.2530 s | 0.2369 s |
| Integrated CPU/CUDA profile workload | 40.479 s | 41.079 s |

These are paired release runs on the same host/settings, not statistical claims
of speedup from refactoring. No material performance regression was observed.
The unstripped binaries grow about 2%; loaded text grows 24,320 B. This is a
reported tradeoff, not a binary-size reduction claim. Source/support complexity
reduction and ownership clarity are the benefit. Build time is effectively
unchanged at this measurement resolution.

An initially noisy Agent clone measurement was investigated with nine alternating
before/after runs. Median microseconds: inspect 8.457 → 8.380; mutation
15.319 → 15.816; draft clone 52.800 → 55.856; experiment setup
241.696 → 233.712; JSON round-trip 2.610 → 2.615. No material end-to-end
Agent regression was established. The 54.0% provider-context byte reduction is
measured directly; no model latency/token-cost improvement is inferred.

### Preserved GPU performance and equivalence

- **64³ CFD, five steps including initialization/readback:** CPU 5.6413 s,
  CUDA 0.80145 s, **7.04× end-to-end** (before 6.80×). CUDA device interval
  0.72931 s; per-step CPU/CUDA 1.1225/0.14795 s. Velocity/pressure/temperature
  deltas 4.615e-12 m/s, 6.273e-11 Pa, 8.208e-11 K; divergence 1.006e-9 /s,
  mass imbalance zero, energy residual -8.87346e-14 J. Peak device runtime
  allocation **97,477,320 B**.
- **T10 59,823 DOF:** CPU IC(0) 17.3018 s, CUDA Jacobi 2.60401 s,
  **6.64×** (before 6.45×), same established backend solver choices/tolerance.
  Displacement delta 7.052e-12 m, CUDA residual 7.775e-10, iterations
  1,403/4,701; GPU peak 61,006,243 B. Symbolic/numeric element assembly and
  recovery remain CPU by design; sparse execution is accelerated.
- **Transient thermal FEM, 19,941 nodes / 100 steps:** three-run medians CPU
  1.6201 s, CUDA 0.63848 s, **2.54×**. Temperature delta 1.1602e-9 K;
  energy difference 5.5262e-6 J; GPU peak 7,644,409 B.
- The largest current CPU structural benchmark was 94,503 DOF / 20,736 T10
  elements, 28.3521 s, 1,427 iterations, residual 7.2968e-10. Numerics process
  peak RSS was 196,244 KiB (before 196,044 KiB).

Small CUDA cases remain slower; AUTO thresholds and CPU-retained electronics,
rigid bodies and fluid networks are unchanged. Initialization/transfer are
included above. These figures demonstrate preserved acceleration, not new kernel
optimization. No CUDA kernel or precision policy changed.

The [validation ledger](metrics/phase13-validation.json) records all gate outcomes,
timings, log paths, source fingerprints and limitations. Raw logs remain in ignored
`build/current-*` and `build/phase13/`. The committed report/metrics retain the
compact numerical evidence; regenerating build state does not erase the policy or
scientific reference values.

## Deletions and remaining debt

The compatibility reset removes concepts rather than disguising them behind
wrappers. Two obsolete binary fixture payloads (546,296 bytes total) were also deleted.
Production bytes decrease slightly; support/build/history boilerplate
decreases more substantially. Physical production LOC increases slightly due
to explicit ownership comments and splitting the largest solver function; LOC
reduction was not used as a correctness or clarity target.

[Architectural debt](ARCHITECTURAL_DEBT.md) is short and prioritized: large compact
functions remain in Agent/UI/thermal paths, result I/O can leave unpublished
partial directories, core domain-header coupling remains, and some tests share
ignored output paths. Snapshot history, dense/sparse specialization and CPU-only
small domains are deliberate tradeoffs, not abandoned scaffolding.

## Dependencies and preservation

No new production or development dependency. Existing optional CUDA toolkit and
ngspice oracle only. Work stays under `/data/lab`, branch main, existing history
preserved. `/data/ai` and `/data/monitoring` were not modified; no model downloads,
Mac access, new domain or Phase14 work occurred.

## Git

- `6f6378e`: audit and baseline metrics before production edits.
- `15dc834`: compatibility reset and ownership/persistence/numerical cleanup.
- `f506271`: compact provider schema projection and current workflow fixtures.
- Final validation/report commit: recorded in the terminal completion summary.
  The report does not embed its own self-referential commit hash.

## Next recommendation

The planned direction is **advanced physical fidelity**, with numerical evidence
and model validity gates preserved. Address the short “before advanced fidelity”
debt list when touching those paths. No next phase has been started.
