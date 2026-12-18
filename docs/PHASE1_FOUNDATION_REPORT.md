# Phase 1 Foundation report

Location: `/data/lab`. Date: 2026-10-12. Branch: `main`.
Functional Foundation acceptance: **PASS**. No Phase 2 systems implemented.
A historical temporary-file containment exception is recorded under Preservation;
the literal never-write-outside-root operating rule was not fully achieved.

## Architecture

Implemented: opaque Project Definition, stable IDs, typed hierarchical entities,
separate component tables, independent domain graphs, transactional Command Core,
undo/redo, versioned persistence, Box evaluation, mesh generation, picking,
presentation/camera state, custom UI, native platform adapter and headless CLI.
Simulation is a separate instance/time/version scaffold only; there is no solver.

All project-owned code is C17, with double authoritative quantities and SI units.
Coordinates are right handed: +X right, +Y forward, +Z up. UI orientation uses
degrees; the stored local XYZ Euler orientation uses radians. Global transforms
compose parent transforms. Geometry definitions remain parameters, evaluated
Boxes retain provenance IDs, and meshes are derived rendering data.

One monotonic uint64 namespace identifies entities, graphs, nodes, ports and
connections. Zero is null; exhaustion is handled. Allocator state survives save,
load and history. Entity names/hierarchy/order do not define identity. Components
are keyed by entity ID and kind, outside Entity. Scene cycles are rejected;
domain cycles are allowed unless a graph explicitly requires acyclicity.

Core editing creates and validates a candidate before publication. History owns
snapshots; an active transaction owns its initial snapshot. Apply/allocation
failures leave valid state and roll back active transactions. Undo/redo are
allocation-free swaps. A committed new edit invalidates redo. Simulation state
and UI state are excluded from editable snapshots and project persistence.

## Code

| Module | Files and purpose |
|---|---|
| Public interfaces | `include/lab/{core,geometry,render,ui,app}.h` |
| Model | `src/core/project.c`, `internal.h`: ownership, tables, IDs, invariants |
| Commands | `src/core/command.c`: validation/publication, transactions, history |
| Persistence/text | `src/core/persistence.c`, `text.c`, `text.h`: bounded parsing, atomic saves |
| Console | `src/core/console.c`: common text-to-command adapter |
| Geometry | `src/geometry/geometry.c`: Box evaluation, bounds, tessellation, ray tests |
| Renderer | `src/render/render.c`: camera, grid/axes, shading, float draw lists, font |
| UI | `src/ui/ui.c`: hit testing, buttons, text fields, keyboard focus |
| Application | `src/app/editor.c`, `labctl.c`, `acceptance.c`: native layout, CLI, event-driven demo |
| Platform | `src/platform/native.c`, `sokol_impl.c`: isolated Sokol/GL integration |
| Tests | `tests/test_core.c`, `test_geometry_ui.c`, `test_failures.c`, `demo.commands` |

Physical lines, including comments and blank lines (not a complexity metric):

- Project-owned C source `.c`: **1,479 lines**, including tests and adapter glue.
- Project-owned C headers `.h`: **209 lines** (public and private).
- Total project-owned C/C-header lines: **1,688**.
- Production source plus headers: **1,433**; C tests: **255**.
- Third-party Sokol header code: **44,699 lines**, separately counted.
- No project-owned C++ files. No generated binaries or logs committed.

The plain Makefile builds `liblab.a`, `labctl`, `lab` and tests. Default project
warnings are `-Wall -Wextra -Wpedantic -Werror`. CPU tests require no graphics
headers or window. Memory ownership is explicit and documented in public APIs.

## Dependencies

Vendored code: Sokol `401f21f8b7039258c35fef75c11d9a8a0e616771`,
zlib/libpng license, exactly `sokol_app.h`, `sokol_gfx.h`, `sokol_glue.h` and
LICENSE; offline integrity verification passes. The platform layer alone includes
Sokol. No UI framework, CAD/physics engine, serialization dependency, font library
or AI runtime is used.

System platform ABI: X11 `1.8.7`, Xi `1.8.1`, Xcursor `1.2.1` (MIT/X11),
libglvnd `1.7.0` (MIT), Mesa `25.2.8` (MIT/constituent licenses), glibc `2.39`
(LGPL-2.1-or-later). Exact Ubuntu package revisions and all local development/test
archive SHA256 values are recorded in `docs/DEPENDENCIES.md` and
`third_party/platform-packages.json`. All twelve downloaded development/test
archives total about 2.7 MiB and remain ignored under `.local/packages`.
Offline extraction/rebuild was verified. No system packages were installed.

## Project format

Document/operation/simulation versions: **1 / 1 / 1**. A project directory contains
one inspectable `manifest`. No raw C structs or pointers are serialized. The
writer uses decimal doubles, escaped names and deterministic ordering. Save
flushes/fsyncs a temporary file, atomically renames it and fsyncs the directory.
The loader builds and validates a candidate, with explicit version dispatch.
Unknown versions and malformed input fail without replacing the open project.

Round trip: **PASS**, including IDs, hierarchy, names, transforms, components,
allocator and domain records. Byte-identical unchanged saves: **PASS**.
All three independent future-version rejections: **PASS**.
Exact grammar, bounds and numerical conventions: `docs/PROJECT_FORMAT.md`.

## Command Core

Implemented commands: CreateEntity, DeleteEntity (subtree), RenameEntity,
SetTransform, ReparentEntity, SetBox, SetDisplay, CreateGraph, CreateNode,
CreatePort and Connect. All definition editing from GUI/console/CLI uses these
commands. Loading is a separate validated document-replacement boundary.

Transactions: **PASS**; grouped commit, rollback on command/parse/allocation
failure, explicit rollback, one-step grouped undo and redo. Undo/redo: **PASS**;
ID and hierarchy restoration and redo invalidation tested. Empty commits do not
create history; nested transactions are rejected. Referenced entity deletion is
rejected rather than leaving dangling domain references.

## UI and renderer

Own UI: **YES**. Fixed BUILD workspace with tree, perspective viewport, inspector
and command/log area. Custom panels, labels, buttons, editable text/numeric fields,
selection highlights, keyboard focus/Tab, Ctrl+A, Escape, resize handling and
independent tree/inspector/log scrolling are implemented. Widgets hold copies and
submit commands. Selection is one shared stable ID.

Inspector: ID, type, name, parent, position, rotation, scale and Box dimensions.
Create/delete/undo/redo/save/reload toolbar actions are usable. Console and
`labctl` share the same textual protocol and Command Core. Camera orbit/pan/zoom,
world grid, colored XYZ axes, shaded Boxes, edges and selection highlighting work.

Backend: **Sokol + X11/GLX + OpenGL 3.3**. Validation used Mesa **llvmpipe
(LLVM 20.1.2, 128 bits)**. CPU picking intersects exact transformed Boxes, not just
world AABBs. Framebuffer validation found **1,447 selected-edge pixels** and
**27,692 shaded-object pixels** in the viewport. Capture: ignored
`build/acceptance.ppm`; it was also visually inspected during development.

## Testing

Final clean rebuild and validation:

| Check | Result |
|---|---|
| `make clean` then `make -j2` | PASS |
| `make test` | PASS: 9 scenario groups, 1,969 direct assertions plus 29 app acceptance checks |
| `make debug` | PASS, build and all tests |
| `make sanitize` | PASS, AddressSanitizer and UndefinedBehaviorSanitizer |
| Sanitized native build + GPU acceptance | PASS, 31 checks, no sanitizer or leak failures |
| `make acceptance` | PASS, 29 application checks plus 2 actual framebuffer checks |
| `labctl --script tests/demo.commands` | PASS, command sequence and disk reload |
| Vendor checksums / offline package extraction | PASS |

Fault injection exercised **42 distinct command allocation-failure positions**,
including transaction rollback. ID exhaustion and IO errors are tested. A fixed
256-input parser mutation corpus rejected 247 malformed variants; all accepted
variants produced valid projects. Numeric non-finite inputs, truncated records,
missing components, bad escapes, invalid versions and trailing data are tested.

The acceptance demo starts blank, creates A/B, manipulates the camera, picks A,
edits inspector name/position/rotation/dimensions, reparents through the console,
deletes B, undoes/redoes, commits and atomically undoes a grouped edit, creates a
persisted child, saves, destroys the editor instance, reloads it, verifies IDs and
hierarchy, and checks failed-transaction rollback. A separate CLI process also
loads the persisted project. No known crash remains in this scenario.

The automated native run injects the same project-owned events used by the
platform adapter; it does not emulate physical desktop mouse/keyboard hardware.
No physical GPU benchmark was performed. No sanitizer suppression or leak-check
disabling was used. Validation logs are ignored under `.local/validation`.

## Git

Initial commit preserved: `2e1b114` (Initialize laboratory project).
Five local milestone commits were created during the task:

1. `98cc2c5` — Establish C17 project model and transactional command core.
2. `d6f32ba` — Add atomic versioned persistence and shared headless command console.
3. `ece2cc9` — Add native custom editor, Box renderer, picking and acceptance workflow.
4. `8dc32fc` — Harden failure paths and validate Foundation editing workflows.
5. The commit containing this report — Complete Phase 1 Foundation documentation and validation.

Final implementation commit: `8dc32fc`. Final repository commit is the commit
containing this report; resolve its exact hash with
`git log -1 --format=%H -- docs/PHASE1_FOUNDATION_REPORT.md`. Its literal hash is
also in the final terminal summary and ignored `.local/validation/final-summary.txt`.
This avoids embedding a commit's own hash in its tracked contents.

Final clean working tree: **YES**, checked after the report commit. Only documented
ignored build/runtime/local dependency artifacts remain. Branch stayed `main`;
no other repositories, forks, branches, remotes, pushes or publishing were created.
README content and existing ignore rules were preserved and extended.

## Preservation

All retained project source, documentation, vendored dependencies, build outputs,
logs, caches and test projects are under `/data/lab`. No task operation modified
`/data/ai` or `/data/monitoring`; neither directory was used for project storage.
No models were downloaded or duplicated.

Historical exception: initial failed Xvfb runs used transient `/tmp` display lock
files because Ubuntu ignores non-root `-nolock`. Xvfb removed those locks on exit;
no task-created external file remained. The test helper was corrected to relocate
lock and XKB paths in an ignored local copy, disable Unix sockets and use private
TCP authentication. A subsequent strace file-write audit found **no absolute
write paths outside `/data/lab`**, excluding device/proc IO. The literal
all-work-contained-from-the-start rule is therefore **NO**, while final retained
project containment and both infrastructure preservation checks are **YES**.

## Actual Foundation limitations

- Linux/X11/GLX is the implemented backend; no Wayland-native, macOS or Windows adapter.
- Box geometry only. No CAD feature system, geometry kernel, simulation or AI.
- Snapshot history is unbounded until allocation failure; table lookups and much
  validation are linear/quadratic. This is a small-scene foundation, not a tested
  large-assembly editor. Entities are capped at 10000; render buffer is bounded.
- Positive scale and documented numerical ranges only. Extremely compounded
  hierarchy transforms can exceed the evaluator/display range and be omitted.
- Domain ports have names and endpoints but no physical type semantics; graph
  removals are not exposed. Undo removes newly added graph records.
- Text names are printable ASCII; custom glyphs display lowercase as uppercase.
  Text editing is select-all/end-editing, with no clipboard or arbitrary caret.
- No drag reparent, gizmos, multi-selection, file picker, autosave or unsaved-close
  confirmation. Explicit save is required. Toolbar path and console paths are separate.
- Concurrent document writers are last-writer-wins; no multi-process merge/lock protocol.
- Best UI layout requires about 1000x700 or larger; very small windows remain
  memory-safe but are not a supported editing layout.
- Build reproducibility uses pinned vendored code and extracted headers against
  an existing Linux platform ABI; it is not a hermetic OS/compiler/driver image.

## Next logical sector — recommendation only

A focused parametric geometry sector: explicit feature/dependency definitions,
parameter expressions with dimensional checks, deterministic reevaluation and
provenance, plus bounded history/caching policies measured against larger scenes.
Keep these changes behind the established definition/evaluation/render boundaries.
Do not begin mechanics, electronics, solvers or AI integration without a separate
approved Phase 2 task. No such work was started.
