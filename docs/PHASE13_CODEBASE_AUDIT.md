# Phase 13 codebase audit (before implementation changes)

Baseline: main `82af5b147dcd5fb409a596a3a72bed811767e135`, clean tree.
This audit precedes broad edits. Historical reports remain evidence, not current
compatibility promises. No physics extension or scientific tolerance change is planned.

## Measurements

`tools/codebase_metrics.py` measures tracked project-owned C/CUDA/Objective-C,
headers and generated includes, excluding vendored code. Physical lines alone
understate complexity: many functions are compressed onto a few very long lines.
Function/token/branch counts are lexical estimates, not a compiler complexity proof.
The complete baseline is in `metrics/phase13-before.json`.

- 205 production files including 16 generated `.inc` files; 189 source/header files.
- 128 production translation units; 46 public headers.
- 17,577 physical production lines: C 14,903; headers 1,923; generated includes
  613; CUDA 57 plus CUDA headers 44; Objective-C 37.
- Tests: 2,760 physical lines; approximately 1,207 production function definitions.
- Largest file by bytes: Agent API, 60,143 bytes / 378 lines. Other hotspots:
  mechanics editor 42,488 B; CAD editor 40,795 B; electrical editor 34,953 B;
  experiment implementation 34,535 B; structural editor 32,998 B.
- Largest function: structural `solve_impl`, 6,205 tokens / 15,974 bytes / 98 lines.
  Agent `dispatch`: 5,032 tokens; Agent UI: 4,005; CAD inspector: 3,625;
  mechanics console: 3,272; thermal FEM solve: 3,194.
- CPU release application: 6,668,880 B; CUDA application: 7,260,144 B.
  Defined symbols 2,060 / 2,171; global text symbols 1,079 / 1,091.
- Fresh `make -j4 ... all`: CPU 6.807 s; CUDA 7.277 s, separate build directories,
  existing host toolchain. No clean of user runtime/build state.
- Accepted baseline full core tests: release 347.826 s; debug 1436.838 s;
  ASan/UBSan 4522.051 s. These are the completed Phase 12 gate records, not
  newly claimed Phase 13 passes. Final current-functionality suites run again.

Include fan-in/out is recorded in the JSON. `core.h` is a domain-definition umbrella;
`internal.h` owns project storage. Numerical-only clients currently inherit more
model definitions than they need. Build source lists and test link rules are repeated.
No production dependency was installed for this audit.

## Ownership and module map

| Area | Current owner / lifecycle | Finding and decision |
| --- | --- | --- |
| Project / CAD | Editor owns definition and snapshot history; const views borrowed until mutation. CAD cache owns derived evaluations. | Preserve stable IDs and typed tables. Reuse existing index in command lookups; consolidate publication, not snapshot semantics. |
| Commands | Clone candidate, mutate, reindex, validate, allocate history, publish. Draft publication repeats history/revision work. | One publication helper with explicit transfer of ownership; preserve rollback and high-water IDs. |
| Mechanics | Simulation owns frozen definition, preallocated body/contact state; solver and presentation separate. | Keep contact integration specializations; remove only old experiment/schema paths and needless utilities. |
| Electronics | Circuit borrows immutable definition; owns MNA/device workspaces; dense/sparse choices are real algorithms. | Retain both; inspect CSR pattern and linear algebra overlap rather than invent a device metaprogram. |
| Lumped thermal / fluid | Runtime borrows frozen definition; owns temperatures/network solver state. | Keep distinct network equations. Shared material and coupling helpers only where semantics match. |
| FEM | Dedicated mesh/cache, T4/T10 formulations, structural and heat result owners. | Shared facet selection and mesh/sparse traversal are real duplication. Split structural assembly/load/recovery responsibilities without changing summation order. |
| CFD | Frozen definition, dedicated Cartesian grid, host fields and optional resident CUDA representation. | 2D and 3D differ in staggering/halo layout; no forced nz=1 unification. Consolidate shared diagnostics/setup only where exact semantics match. |
| Numerics | CSR/CG/IC0, general GMRES/ILU, verification evidence. | Remove FemSparse/macro aliases and passthrough wrappers; centralize real repeated serialization/math contracts. Keep general MNA separate from SPD solves. |
| Compute | Opaque CPU/CUDA contexts own buffers; deferred destruction until children release; per-solve CSR snapshot. | Legitimate boundary. Keep FP64, explicit errors, cancellation and device residency. Move execution-only types out of public sparse API. |
| Results | Domain-owned immutable arrays plus frozen definitions and backend provenance. | Three near-identical little-endian/checksum streams and version forks. One small internal stream helper; current payloads remain distinct. |
| Agent | Host borrows live editor; sessions own drafts/results/audit; main thread executes requests. | Duplicate tool spellings and a monolithic dispatch. Keep security/permissions; consolidate aliases and related dispatch responsibility. |
| UI / renderer | App owns transient presentation; canvas/font references own draw resources; platform owns native GPU/window. | Preserve design system. Private App implementation header; consolidate actual repeated control patterns, not a new widget framework. |
| Platform | Shared native loop + Linux GL / macOS Metal adapters. POSIX process/socket helpers isolate OS behavior. | Preserve both platforms and CPU-only builds. Historical phase validation scripts are redundant orchestration. |

## Compatibility removal inventory

1. Manifest accepts eight version triples and dispatches records by historical
   domain introduction. Replace with one `LAB 9` header and no migration dispatcher.
2. Mechanics collider/settings, structural studies, thermal settings and CFD
   records accept old short field lists. Remove old lengths/default upgrade paths;
   update current console scripts/fixtures to the complete schema.
3. Experiments accept metadata versions 1–5 with conditional channel/model fields.
   Keep only a new current experiment schema tied to document 9.
4. Structural and CFD result readers accept v1 and v2, synthesize missing values,
   carry legacy warning bits, and reconstruct old definition/grid hashes. Delete
   these paths and old binary fixtures; reject unsupported formats explicitly.
5. Missing compute provenance is treated as legacy UNKNOWN. Current results must
   supply current provenance; optional *unmeasured equivalence* is still a real
   current state and must remain distinct from missing mandatory metadata.
6. API v1 tools include equivalent summary/status/step/discovery spellings.
   Introduce only API v2, remove aliases, and replace per-phase schema digests
   with one current registry contract. No v1 adapter.
7. Caches are derived/in-memory and keyed by identity; no cache migration is
   justified. Remove obsolete compatibility claims, keep stale invalidation.

## Prioritized work / validation boundaries

1. Compatibility reset and fixtures, with current round-trip/malformed tests and
   explicit old-version rejection. No silent conversion of user `.local` projects.
2. Core publication/lookup and result stream ownership. Allocation-failure and
   atomic save/history tests gate these edits.
3. Numerical/FEM shared contracts and CPU/CUDA orchestration. Patch, bending,
   modal, spatial heat, CFD conservation and backend equivalence gate changes.
4. API dispatch/serialization and public header reduction; security/draft/budget
   and schema tests remain mandatory.
5. Build/test orchestration and existing record-generator duplication. Consolidate
   the existing small generators; do not create a new generic schema framework.
6. Rewrite current architecture/development/format docs; keep a short debt list.

No claim that every apparently unused symbol is dead: public/module boundaries,
platform entrypoints and callback references require caller inspection. Explicit
specializations that remain useful (T4/T10, dense/GMRES, CPU/ CUDA kernels,
2D/3D staggering, lumped/spatial heat) will be retained.

Final validation: full current C/API/native release/debug/sanitizer matrix,
CUDA canonical equivalence and Compute Sanitizer, CUDA-free fresh build,
portability/vendor checks, and representative before/after timings. Historical
migration acceptance is replaced with rejection; scientific coverage is retained.
