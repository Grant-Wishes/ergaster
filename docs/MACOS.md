# Apple Silicon macOS

Phase 16 validates the current Phase 1–15 application on native Apple M4 CPU
with Cocoa/Metal graphics. The full regression includes current nonlinear,
thermal, advanced-fluid, transfer and Engineering API v2 workflows. See the
[Phase 16 integration report](PHASE16_MACOS_PRODUCT_INTEGRATION_REPORT.md) for
measured results, the review project and remaining limits. The connected displays
are 1×; true 2× Retina validation is **NOT AVAILABLE** on this setup.

## Native prerequisites and commands

Use an Apple Silicon Mac, macOS 12 or later, with Apple's Command Line Tools
selected (`xcode-select -p`, `xcrun --find clang`). No Homebrew, Xcode GUI project,
Rosetta, x86 binary, downloaded SDK or additional UI library is required.
Python 3 is used for development tests/packaging and optional cloud transport;
if absent, obtain it through a trusted native installation before those scripts.
The shared C application/core itself has no Python/model/cloud startup dependency.

From the repository root:

```
make
make test check-portability
make debug
make sanitize
make app
open build/Ergaster.app
# Pass an explicit project path (directory-based format):
open build/Ergaster.app --args "/Users/you/Projects/Motor Arm.lab"
# Or launch directly with standard argv handling:
build/Ergaster.app/Contents/MacOS/lab "/Users/you/Projects/Motor Arm.lab"
build/Ergaster.app/Contents/MacOS/labctl system-info
```

`tools/validate_macos.sh` performs a clean build and the full current release/debug/ASan+UBSan
matrix, including eight native acceptance families in all three release themes.
It packages Ergaster.app after the matrix passes. It refuses non-Darwin/non-arm64 hosts. A logged-in
window session is needed for its native frame acceptance. `run_native_macos.py`
uses the actual backend, not Xvfb or accessibility automation. Metal frame checks
validate resources and submitted drawing; framebuffer pixel appearance is a
manual gate because Sokol's drawable is framebuffer-only. A blank/unread buffer
is never reported as a successful pixel readback.

## Implementation boundary

- `native.c`: shared Sokol lifecycle, logical input, GPU upload, draw calls,
  clipping, shutdown and native acceptance. No GL/X11/Cocoa/Metal headers.
- `linux.c`: X11 preflight, GL diagnostics/readback, clipboard via Sokol.
- `macos.m`: Cocoa preflight and project-panel interface, Metal diagnostics,
  clipboard via Sokol. Objective-C and native types stay here.
- `sokol_impl.c` / `sokol_macos.m`: platform-selected compilation of the same
  pinned third-party implementation. Darwin uses ARC and Metal.
- `common.c` / `posix.c`: portable metrics/actions/path policy and isolated
  OS/POSIX timing, resource discovery, durable sync, process and socket helpers.

Pinned Sokol `401f21f8b7039258c35fef75c11d9a8a0e616771` remains unchanged.
The shared canvas supplies homogeneous clip coordinates and vertex colors.
`shaders/vertex_color.json` is the sole bounded shader definition;
`tools/generate_shaders.py` v1 emits committed GLSL330/MSL source. Normal builds
are offline and do not need the generator or sokol-shdc. Metal maps the shared
[-w,w] clip depth to [0,w]. Tessellation, projection, lighting and UI remain shared.
`make check-portability` verifies generated files and native-header boundaries.

Sokol is configured for high DPI. UI layout and hit testing use logical units;
mouse pixel coordinates/deltas are divided by scale once; viewport/scissor
rectangles are multiplied by scale once. GPU buffers keep the same clip space.
Command-Z/Shift-Command-Z/Command-S/Command-A and clipboard actions map to semantic
commands; Linux retains Control shortcuts. Simulation dt is never display time.

Source references: pinned Sokol header documentation, Apple's
[OpenGL-to-Metal guidance](https://developer.apple.com/videos/play/wwdc2019/611/)
and [native panel API](https://developer.apple.com/documentation/appkit/nssavepanel/runmodal%28%29?language=objc).
These sources inform implementation; native evidence is recorded separately in
the Phase 16 report.

## Paths, processes and secrets

The name, ID and version are centralized in `include/lab/platform.h`. Ergaster keeps
the existing state directory for [compatibility](COMPATIBILITY_POLICY.md#ergaster-v01-naming).
Default state/config/log root:

- Linux: `$XDG_STATE_HOME/org.laboratory.development`, otherwise
  `$HOME/.local/state/org.laboratory.development`.
- macOS: `$HOME/Library/Application Support/org.laboratory.development`.

`LAB_STATE_DIR` overrides the root. Repository launch/test tooling explicitly
sets it to `.local`, keeping DGX work contained. Projects use caller-selected
paths; no `/data/lab` path is compiled into production code. Cloud resources are
located from the executable/bundle Resources, installed share directory, source
checkout ancestors, or explicit `LAB_RESOURCE_DIR`. The bundle includes the
optional Python provider helper under Resources/tools; it is not cwd-dependent.
`LAB_PYTHON` selects the interpreter executable, otherwise PATH resolves python3.
No Mac model is selected/installed; local adapters remain executable-based.

Provider launch uses posix_spawn, a dedicated process group, nonblocking channels
and descriptor inheritance control. Darwin uses CLOEXEC_DEFAULT/SO_NOSIGPIPE;
Linux uses closefrom spawn actions/MSG_NOSIGNAL. The process adapter is the only
place those policies differ. Unix sockets/stdio and all API v2 schemas are shared.
No TCP service was introduced. Very long Unix socket paths fail explicitly;
`LAB_AGENT_SOCKET` can select a shorter private path.

Secret Store v1 reads bounded environment references. The backend enum reserves
Keychain but deliberately returns unavailable: **Keychain is not implemented**.
No credentials enter documents. This seam permits a future reviewed native
Keychain adapter without changing engineering tools or model code.

## Bundle and limitations

`make app` requires genuine Darwin arm64 binaries, checks them with `lipo`, and
creates Contents/MacOS/{lab,labctl}, Contents/Resources/tools/agent_provider.py
and Info.plist from centralized product identity. It refuses Linux; no fake
Mac binary is produced. This is a local development bundle, without distribution
signing/notarization or App Store work. Finder document-open events/associations
are not registered yet; use `--args` or the direct executable. Cmd+O uses the native Open panel after current edits have been saved.

Text storage/parser/editing supports validated UTF-8. Current UI text uses the
bundled Inter/Roboto Mono fonts. Full font shaping, grapheme-cluster editing and
complex-script IME composition remain uncertified. Native text/clipboard,
Command shortcuts and persistence are exercised in the integration report.

## Appearance and editing

The app includes Inter/Roboto Mono assets, vector icons, Dark/Light/System themes
and a four-sample Metal pipeline. System follows effective macOS appearance;
preferences stay in local user state. Cmd+O opens a project after current changes
have been saved. Cmd+L shows/hides the console. Command Save/Undo/Redo and clipboard
operations retain their native mappings. F/Shift+F, O and 1–7 control CAD framing
and projection when text does not have focus. Minimum supported editing size is
1280 × 720 logical points. Splitters resize the project and Inspector panes.

Retina remains **implemented / awaiting real 2× validation**. The development
machine's two monitors expose 1×; scalable vector icons and logical font metrics
are preparation, not proof of physical HiDPI correctness. See
`PHASE16_MACOS_PRODUCT_INTEGRATION_REPORT.md` for the current screenshot and
regression record.

## Mac cycle 23 (Phase 23H-close on macOS)

The [Mac cycle 23 report](MAC_CYCLE_23_REPORT.md) validates the application at `ec1e0f6` plus the fixes of the cycle on the Apple M4, and the
[hand checklist](MAC_CYCLE_USER_CHECKLIST.md) is what to do with the window. What the cycle changed for the platform:

* **`-ffp-contract=off` on every host** (`CFLAGS_PLATFORM` in the Makefile). Apple clang fuses `a*b+c` on arm64 by default and gcc in ISO mode does not; with the default
  the Mac printed other LDLT profiles and iteration counts than the DGX, with `off` the outputs of the two machines agree to the digits that matter (physical quantities
  to 1e-9, inertia exactly). CUDA already used `--fmad=false`.
* **No GNU linker `--wrap`.** Apple's `ld` has none: the allocation-failure test of the nonlinear shell is a normal `FAULT_TEST` (compile-time redirection of the project
  objects), and the spy on `lab_ldlt_solve_refined` renames the call in the two driver files that make it.
* **`mkdtemp` is declared in `<unistd.h>` by Apple's SDK** (and in `<stdlib.h>` by glibc): include both.
* **CUDA-only tests are skipped and counted.** `make test` prints `SKIP CUDA: 5 CUDA-only tests ...`; `make CUDA=1` on macOS stops with an explicit message instead of failing at `nvcc`.
* **Memory budget.** Outside Linux the solve budget is half of the physical memory (`lab_available_memory_bytes`): 4 GiB on a 16 GB Mac, so a quadratic mesh that the DGX
  accepts (the I-beam thin-wall mesh of `test_thin_wall`: 5.1 GiB) is refused there with `MEMORY_BUDGET_EXCEEDED`, which is the intended behaviour. `LAB_SOLVE_MEMORY_MB` overrides it.
* **Screenshots of the window, never of the screen:** `python3 tools/mac_window_shots.py OUTDIR -- build/release/lab --study-acceptance` captures the Ergaster window at the
  `lab_acceptance_hold` points of the acceptance (needs the Screen Recording permission of the terminal).
* **Comparing two machines:** `tools/compare_test_logs.py` (number by number on two `make test` logs) and `tools/mac_cycle_numeric.py` (the Box gates, the nine demo studies and the
  arc-length curves at full precision, measured on each machine and compared).
