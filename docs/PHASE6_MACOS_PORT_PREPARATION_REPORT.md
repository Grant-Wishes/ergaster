# Phase 6 — macOS / Apple Silicon port preparation

**READY FOR NATIVE MAC VALIDATION. Native macOS validation: NOT PERFORMED.**
All implementation and validation in this phase ran on Linux ARM64 / DGX.
Accepted starting commit: `068ab785d506d19f13f21c590dbebe8510a9d8fd` (`main`).
No Mac was accessed and no Apple SDK, model or cross-compiler bundle downloaded.

## Portability audit and architecture

`PORTABILITY_AUDIT.md` classifies the source/build/runtime/test findings. Fixed
or isolated: GL/X11 use inside shared lifecycle, pixel-sized UI assumptions,
Ctrl-only shortcuts, ASCII name/token filtering, cwd-relative cloud helper and
GUI state paths, MSG_NOSIGNAL, fork/exec provider creation, scattered clocks and
GNU ld allocation wrappers. Portable POSIX locale/file/lock/socket/poll code is
retained rather than rewritten as a general OS framework.

`include/lab/platform.h` is the project-owned boundary. `common.c` owns logical
metrics, semantic actions, path policy and bounded secret references. `posix.c`
owns monotonic time, state/resource discovery, durable sync, safe socket sends
and process creation. Linux uses closefrom spawn actions and MSG_NOSIGNAL;
Darwin source uses CLOEXEC_DEFAULT and SO_NOSIGPIPE. Model, CAD, mechanics,
electronics, controllers, experiments, Agent Runtime and custom UI remain one
shared C17 implementation. No scientific equation or solver version changes.

The native event loop remains the authoritative project owner. Providers use
posix_spawn with separate process groups; children cannot mutate model memory.
Cleanup moved to Sokol's lifecycle callback because Cocoa's NSApp run does not
return to main. That callback releases rendering resources, providers, sockets,
writer locks and application data; native acceptance failure is propagated.

## macOS implementation — source prepared, not compiled on Mac

- `macos.m` implements Cocoa main-thread preflight, native project-panel service,
  Metal diagnostics and Sokol clipboard integration.
- `sokol_macos.m` compiles the pinned window/GPU implementation as Objective-C
  with ARC. Objective-C/native types do not enter public engineering APIs.
- Shared `native.c` owns entry, lifecycle, event translation, GPU resources,
  rendering and shutdown. Linux-only DISPLAY/Xlib/GL readback is in `linux.c`.
- The Metal path selects SOKOL_METAL and supplies generated MSL vertex/fragment
  entry points. Linux keeps OpenGL. Shared rendering geometry/UI is unchanged.
- Logical window dimensions are distinct from drawable pixels. Input scales
  down once; GPU viewport/scissor scale up once. High-DPI is enabled.
- Command shortcuts map to the same Undo/Redo/Save/Select All/Copy/Paste actions.
  Control behavior on Linux is preserved; focus, scroll, mouse, text and resize
  remain within the common event model.
- The product name, ID and version are centralized. Bundle preparation creates
  Contents/MacOS/lab and labctl, Resources/tools/agent_provider.py and Info.plist.
  The package script checks actual arm64 binaries and refuses Linux packaging.

Shader source is generated from one bounded `shaders/vertex_color.json`
definition by project-owned generator v1. GLSL330 and MSL sources are committed
for offline builds; the Metal adapter converts [-w,w] clip depth to [0,w].
There is no downloaded shader compiler and no manually divergent shading logic.

## Build and validation status

Linux release/debug and GCC strong-warning builds: **PASS**.
Linux Clang 18.1.3 builds the application and all 28 C test executables; portability
mock tests and the numerical golden fixture also run successfully with Clang.
Two pre-existing misleading-indentation sites were formatted for Clang; equations
and test assertions were not changed to weaken checks.

Darwin Makefile path is prepared: C17 + arm64, minimum macOS 12, Objective-C ARC,
native frameworks, no Linux sysroot or GNU soname linker flags. Fault tests use
separately instrumented project objects instead of GNU --wrap and retain failure
coverage. Apple Clang ASan/UBSan flags are prepared, not exercised on this host.

A static Makefile command-plan/plist check verified intended compiler inputs,
frameworks and bundle metadata. **No Apple compiler/SDK was invoked.** The
LAB_PLATFORM_MACOS_TEST executable checks portable behavior only. The native
validation script was syntax-checked, not executed on Linux.

Future commands: `make`, `make test`, `make debug`, `make sanitize`, `make app`,
then `open build/Ergaster.app`. Full procedure: `tools/validate_macos.sh` and
`MACOS_VALIDATION_PLAN.md`. Native prerequisites are Apple's Command Line Tools
and Python 3 for development/package tooling. No Homebrew/Xcode GUI project or
Rosetta requirement is introduced.

## Paths, persistence and agent portability

Production code contains no `/data/lab` constant. Explicit project paths may
contain spaces/UTF-8. Default state root is Linux XDG state (HOME fallback) or
macOS Library/Application Support, using the central product ID. Development
launch/tests explicitly select repository `.local`. LAB_STATE_DIR and
LAB_RESOURCE_DIR permit controlled relocation. Bundle/executable-relative
resource discovery and LAB_PYTHON remove the cloud helper's cwd/interpreter-path
assumptions. Missing optional provider configuration does not require a model.

`labctl system-info` reports OS, architecture, configured backend and versions,
with null framebuffer scale in headless mode; native startup reports real logical
and pixel dimensions. No private machine identity is included.

Document v4 and v1-v4 loading are unchanged. Strings/numbers are explicit, never
raw structs. Results retain LABTS001: 8-byte magic, LE uint64 channel/sample
counts, sample-major LE IEEE754 binary64, with no alignment padding. Independent
Python decoding checks header widths, exact length, finite values and sample time.
Text serialization remains deterministic and numeric locale-independent.

Atomic project/result writes retain temp file, fsync, rename and directory sync.
The Darwin file helper additionally requests F_FULLFSYNC; failure is reported,
not ignored. Filesystem crash durability still needs the actual Mac test.

Engineering API v1 remains the same 126-tool registry and frozen schema digest.
Stdio/Unix socket framing, revision/draft/transaction safety, process providers
and optional cloud contracts pass on Linux. Mac native transport/process checks
remain outstanding. No TCP/MCP/model dependency was added. Secret Store exposes
environment references and a reserved Keychain backend; **Keychain is not yet
implemented**. Credentials are not stored in engineering documents.

## UTF-8 foundation

Names and console/project tokens accept valid UTF-8 rather than printable ASCII
only. Invalid, overlong, surrogate and truncated sequences are rejected. UI input
encodes Unicode codepoints and backspace removes a whole codepoint; clipboard
paste is bounded. Unicode names survive save/load and CRLF command input works.
Byte capacities remain explicit; no normalization is performed. Numeric expression
and controller-language grammars are unchanged. The existing bitmap glyph set
renders unsupported codepoints as one visible placeholder; complex shaping,
grapheme editing and IME composition are not claimed.

## Cross-platform fixtures and numerical expectations

`tests/fixtures/portable/arm.lab/manifest` is a Linux-written project containing
parametric CAD, materials, automatic mass, rigid bodies/colliders, a revolute
joint/limits, battery, bridge, DC motor, encoder and functional PI controller.
The arm has a Unicode name. `expected.json` defines a 200-step (0.1 s), stride-10
experiment and scalar statistics for stable source/kind channel identities.

Reference final values include joint angle 0.2314612023 rad, joint velocity
2.4036483707 rad/s, motor current -1.6596214528 A, back-EMF 0.4822926019 V and
battery voltage 11.9999781739 V. Compare with relative tolerance 0.002 and absolute
1e-5 in channel units (larger bound), not cross-compiler bit identity. Linux GCC
and Linux Clang currently satisfy that envelope. The file-format round trip is
byte-stable. Native Mac numerical results remain to be measured.

`test_portable_golden.py` uses only public protocol to inspect, draft, rename,
validate, run, inspect channels/statistics, store and commit, then independently
decodes 122 channels × 21 binary samples. The Phase 5 five-request/126-schema
corpus is retained unchanged. Fixture README explains review/regeneration rules.

## Regression evidence

- Accepted Phase 1–5 regression suites: **PASS**. Release final run covers all
  **28 C executables**; full debug and combined ASan/UBSan suites passed, with
  final affected-target/mock rebuilds and reruns after source review.
- Linux Clang 18.1.3: application and all 28 test executables compile with strong
  warnings; portable/mock tests and golden numerical workflow pass.
- Four Python workflows: protocol/ownership, frozen API compatibility, synthetic
  OpenAI/Anthropic contracts, portable project/result fixture: **PASS**. Protocol,
  compatibility and golden workflow also pass with sanitized labctl.
- Linux native acceptance for all five paths: **PASS** in release and combined
  ASan/UBSan builds (32/47/58/110/15 checks). No sanitizer suppressions added.
- Agent fault coverage retains 157 injected allocation failures and 2,000
  protocol mutations; prior CAD/mechanics/electrical failure suites remain green.
- Portable mock checks cover Retina 2x/fractional scale, Command actions,
  default state paths, UTF-8/CRLF, exact widths/binary64, monotonic time, bounded
  environment secrets and broken-socket SIGPIPE handling. These are not native
  Cocoa/Metal validation.
- **Linux ASan PASS; Linux UBSan PASS. macOS sanitizers: prepared, NOT RUN.**

Evidence is retained in ignored `build/phase6-*.log`. Native Linux acceptance
covers Foundation 32, CAD 47, mechanics 58, electrical 110 and AGENT 15 checks,
including the external client and actual GL framebuffer inspection. The Mac
harness does not pretend to perform GL pixel reads: Metal resource/frame checks
and manual pixel-appearance gates are explicitly separate.

## Exact remaining Mac-native work

Compile/link all targets with the real Apple SDK; run every suite and sanitizer;
launch the bundle/native windows; inspect Metal shading/depth/selection; test
Retina scaling, display changes, resize/focus/input and Command shortcuts; verify
Unicode/clipboard; perform CAD/mechanics/rover/controller workflows; exercise
stdio/socket and live external-agent updates; test optional helper from an
unrelated cwd; validate writer locks, full-sync/atomic save and shutdown cleanup;
run the unchanged Linux golden fixture and return a Mac-saved project to Linux.
The numbered checklist and commands are in `MACOS_VALIDATION_PLAN.md`.

Additional honest limits: no Finder document association/open-event handler
(use explicit argv/`open --args`), no signing/notarization, no Metal pixel-readback
assertion, no full Unicode font engine, no Keychain integration, no native Mac
runtime evidence. Native project-panel service is prepared, not a redesigned
file-management UI. These do not imply a completed native port validation.

## Dependencies, Git and transfer

No new third-party source/model/runtime framework. Sokol revision remains
`401f21f8b7039258c35fef75c11d9a8a0e616771` (zlib/libpng); hashes verified offline.
Darwin uses Apple system Cocoa, QuartzCore, Metal, MetalKit, IOKit and AudioToolbox
frameworks. Linux process isolation uses existing glibc >=2.34. Optional Python
standard-library tooling remains the existing dependency.

Three coherent commits on main complete the DGX-side preparation:

1. `7283190` — portable services and shared Cocoa/Metal source/build path.
2. `b9715ce` — cross-platform golden validation and Mac handoff documentation.
3. Final validation/report/export-tool commit containing this report. Resolve its
   exact hash with `git log -1 --format=%H -- docs/PHASE6_MACOS_PORT_PREPARATION_REPORT.md`;
   a commit cannot embed its own content hash. The final terminal summary records
   the resolved hash and clean-tree check.

Transfer bundle: `/data/lab/.local/export/laboratory-phase6-ready.bundle`.
`tools/export_bundle.sh` checks clean main, exports tracked history only and runs
`git bundle verify`. The final export is verified with `git bundle verify` and its main reference
checked against the final repository HEAD. The tracked tree is clean after the
final report commit; ignored validation/runtime artifacts remain local. No build,
cache, model or local project artifact enters the bundle. No remote Git service
was used.

All work remains under `/data/lab`; `/data/ai` and `/data/monitoring` were untouched.
No new scientific domain, AI model or Mac port validation was started elsewhere.
Final status: **READY FOR NATIVE MAC VALIDATION**.
