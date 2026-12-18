# Dependencies and offline rebuild

No UI toolkit, physics engine, serialization library, model runtime or AI model
is used. The native renderer uses the narrowly scoped font rasterizer and assets
documented below. Core and headless clients require only C17/POSIX libc and libm.
Project-owned source has no C++.

## Third-party licences

Ergaster's [AGPL licence](../LICENSE) covers the project’s own code. The bundled
components retain their original terms. The source tree includes the full notices.

| Component | Licence | Notice |
| --- | --- | --- |
| Sokol | zlib/libpng | [Sokol licence](../third_party/sokol/LICENSE) |
| stb_truetype | MIT or public domain | [stb licence](../third_party/stb/LICENSE) |
| Inter | SIL Open Font License 1.1 | [Inter OFL](../assets/fonts/Inter-OFL.txt) |
| JetBrains Mono | SIL Open Font License 1.1 | [JetBrains Mono OFL](../assets/fonts/JetBrainsMono-OFL.txt) |

## Vendored runtime code

Sokol, upstream https://github.com/floooh/sokol, revision
`401f21f8b7039258c35fef75c11d9a8a0e616771`, zlib/libpng license.
Exact unmodified files: `sokol_app.h`, `sokol_gfx.h`, `sokol_glue.h`, `LICENSE`.
They are in `third_party/sokol`; `REVISION` and `SHA256.json` pin provenance and
integrity. Verify offline with `python3 tools/verify_vendor.py`.
Files can be recovered from
`https://raw.githubusercontent.com/floooh/sokol/REVISION/FILENAME`, substituting
the full revision above and one exact filename; verify SHA256.json afterwards.
Normal builds never fetch. No shader compiler or extra Sokol utilities are needed.

Only the native adapters/implementation units in `src/platform/` include Sokol.
The platform adapter translates events and submits our colored triangle draw
lists. Project, geometry, renderer, UI and app contain no Sokol types. Replacing
the backend requires changing those adapter units, not editing project semantics.

Selection rationale: Sokol provides a vendorable C window/input/GPU boundary
with three headers and no toolkit. Direct Xlib/GL would add platform lifecycle
and GL loading code; SDL's installed runtime would require a substantially
larger dependency surface and separate source build provisioning. Sokol's X11
requirements are met by local extracted headers and existing runtime libraries.
The implemented backends are Linux X11 + GLX + OpenGL 3.3 and native macOS Metal.
Other Sokol backends are not wired up or claimed as supported.

## Platform ABI prerequisites (Ubuntu arm64 validation host)

The native link requires X11, Xi, Xcursor, GL, libdl and pthread. These are system
platform libraries, not copied into the project or downloaded as new runtimes.
Observed versions:

| Package | Version | Upstream/license |
|---|---|---|
| libx11-6 | 2:1.8.7-1build1 | X.Org libX11 / MIT/X11 |
| libxi6 | 2:1.8.1-1build1 | X.Org libXi / MIT/X11 |
| libxcursor1 | 1:1.2.1-1build1 | X.Org libXcursor / MIT/X11 |
| libgl1, libglx0 | 1.7.0-1build1 | libglvnd / MIT |
| libglx-mesa0, libgl1-mesa-dri | 25.2.8-0ubuntu0.24.04.3 | Mesa / MIT and constituent licenses |
| libc6 | 2.39-0ubuntu8.9 | glibc / LGPL-2.1-or-later |

System runtime ABI dependencies are replaceable by compatible Linux platform
implementations. This is a reproducible source build against the platform ABI,
not a hermetic compiler/OS/graphics-driver distribution. Package copyright files
are in `/usr/share/doc/PACKAGE/copyright` on the validation host. Mesa software
rendering was used for acceptance; no dedicated GPU performance claim is made.

## Local development and acceptance prerequisites

`third_party/platform-packages.json` pins exact versions, architecture, archive
names and SHA256 for twelve small Ubuntu packages: libx11-dev, libxi-dev,
libxcursor-dev, libgl-dev, libglx-dev, libxext-dev, x11proto-dev, libxfixes-dev,
libxrender-dev, libxau-dev, libxdmcp-dev, xvfb. Archives total about 2.8 MB.
X11 packages use their preserved MIT/X11 copyright notices; GL development
packages use libglvnd MIT. Xvfb is from X.Org xserver, predominantly MIT/X11.
Their full package-specific notices accompany extraction under
`.local/sysroot/usr/share/doc/PACKAGE/copyright`.

`python3 tools/bootstrap_platform.py` downloads the exact pinned package versions
using apt-get download and extracts them under `.local/sysroot`, without system
installation or sudo. Headers are used only by the platform adapter; Xvfb only
by the acceptance harness. Downloaded archives stay in ignored `.local/packages`.
Offline reprovisioning: `python3 tools/bootstrap_platform.py --offline`; then
`make`. If the same headers are already installed system-wide, local provisioning
is unnecessary. The pinned local provisioning manifest covers Ubuntu noble arm64
and amd64 (the amd64 set was added and validated on 3 Dec 2026, on an x86-64
RunPod container with an RTX A5000); the bootstrap takes the entries of the
host's `dpkg --print-architecture` plus the `all` ones. Other Linux
architectures need compatible installed development prerequisites.

Acceptance also uses the host's existing xkbcomp (`x11-xkb-utils 7.7+8build2`),
xkb-data `2.41-2ubuntu1.1`, libxfont2 `1:2.0.6-1+deb13u1build0.24.04.2`, and Python 3
standard library. No Python packages are required. Xvfb comes from
`2:21.1.12-1ubuntu1`, the noble release pocket: the earlier pin `1ubuntu1.8` had
left the `noble-updates` index by December 2026 (superseded by `1ubuntu1.9`), so a
fresh host could no longer download it; the release pocket never changes. `tools/run_acceptance.py` makes an ignored test-only copy
of Xvfb with its NUL-terminated XKB and lock path strings relocated in place;
this modified executable is never distributed or installed. The script fails
if expected strings are absent. Unix sockets are disabled; authenticated TCP
is used for the short-lived test. Authentication, logs, caches and XKB output
stay under the repository. This path relocation currently targets `/data/lab`.

## Phase 2

No new third-party dependencies. Expression parsing, rank/damped least-squares
sketch solving, analytic profile predicates/integrals, hole triangulation, swept
solid evaluation, ID hashing and STL writing are project-owned C17. No CAD kernel
or UI toolkit has been introduced. Existing platform pins remain unchanged.


## Phase 3

No new external dependency. Materials, mass quadrature, broad phase, support
mappings, GJK/EPA, SAT/clipping, impulse constraints, runtime clocks, experiment
storage and line plots are project-owned C17. The CPU implementation uses only
existing C/POSIX/libm facilities. The existing pinned Sokol adapter remains the
only GPU/window implementation boundary. No external physics engine is linked.

## Optional Phase 4 validation oracle (not a build/runtime dependency)

ngspice 42, Ubuntu arm64 package **42+ds-3build1**, is extracted only under
`.local/validation/ngspice/`. Upstream: https://ngspice.sourceforge.io/;
source archive/package provenance: Ubuntu noble universe `ngspice` source
42+ds-3build1. Binary archive:
`https://ports.ubuntu.com/ubuntu-ports/pool/universe/n/ngspice/ngspice_42+ds-3build1_arm64.deb`.
SHA-256: `48a5c269dcb0bb014cba2937edede0d2551008d98a166e4ce329a5c0d820938c`.

Core license BSD-3-Clause; bundled notices also include BSD-4-Clause, Expat,
LGPL-2, PostgreSQL, public domain, and GPL-2+ build/support files; documentation
includes CC-BY-SA-4.0. The complete upstream/package copyright notice is retained
in the extracted `root/usr/share/doc/ngspice/copyright`.
Only `tools/validation/ngspice_compare.py` invokes it. It checks 32 seeded linear
networks plus RC, RL, RLC, diode and PWM examples. No Ergaster production module
links it or invokes it. `python3 tools/validation/fetch_ngspice.py` downloads the
pinned archive, verifies its hash and extracts it locally, without sudo or package
installation. Offline reruns use that retained archive/extraction. The same
version is pinned for amd64 (`https://archive.ubuntu.com/ubuntu/pool/universe/n/ngspice/ngspice_42+ds-3build1_amd64.deb`,
SHA-256 `466c4c06418107ceaa9c9457065b3bb71a9d9dc5ec6fef186d7de9d5208ce8db`); ordinary
offline Ergaster rebuilds do not need it.

Phase 4 adds **no production dependency**. Electrical numerical algorithms,
controller compiler/VM, scheduler, coupling, schematic UI and plots are owned C17.

## Phase 5

No new third-party source or core runtime dependency. JSON, API registry, sessions,
drafts, process protocol, client/server and agent loop are project-owned C17.
Unix sockets, process control and ownership locks are isolated POSIX/Unix adapters.
The optional cloud transport uses the existing system Python 3 standard library
(json, urllib, ssl); no pip package, SDK or framework. Tested interpreter version
is recorded in the Phase 5 report. It is needed only for optional OpenAI/Anthropic
transport, contract tests and audit export, and is replaceable by a process
implementing the same documented protocol. Offline rebuild remains `make`.
No MCP dependency, AI model, external agent install or cloud account is required.


## Phase 6 macOS preparation

No new vendored dependencies or Sokol revision change. Darwin builds select
native Apple system frameworks Cocoa, QuartzCore, Metal, MetalKit, IOKit and
AudioToolbox through the platform target; no framework headers enter core/UI.
The existing Sokol revision 401f21f8b7039258c35fef75c11d9a8a0e616771 is compiled
as Objective-C with ARC on Darwin. Apple SDKs are supplied only by the user's
native Command Line Tools; none were downloaded on DGX. Project-owned shader
generator v1 emits committed source, requiring no sokol-shdc binary or network.
Linux process isolation uses glibc's closefrom spawn action (glibc >=2.34); Darwin
uses POSIX_SPAWN_CLOEXEC_DEFAULT. Python standard library remains optional runtime
cloud transport and development/package tooling. Native Apple validation was
subsequently completed in Phase 6B; see `PHASE6B_MACOS_NATIVE_VALIDATION_REPORT.md`
and the Phase 7 report for current validation and the outstanding 2× display gate.

## Phase 7 typography

The custom renderer uses `stb_truetype.h` at revision
`2c980bb59875b0d32144a71867fbdebb2f77cd20` (MIT/public domain, license in
`third_party/stb/LICENSE`). It is isolated in `src/render/font.c` and reads only
our bundled, trusted font files. Inter is bundled under its SIL Open Font
License in `assets/fonts`, from google/fonts revision
`66928797f271fed5ee428544e7229685e2d90127`. Since ui7 the monospaced face is
JetBrains Mono 2.305 (static Regular, Medium and SemiBold TTF, SIL Open Font
License 1.1, `assets/fonts/JetBrainsMono-OFL.txt`, upstream
https://github.com/JetBrains/JetBrainsMono), copied from the owner's local
download; it replaces Roboto Mono, which is no longer bundled.
`third_party/typography.json` records upstream sources, sizes and SHA-256
hashes; `tools/verify_vendor.py` checks every file. No font download occurs at
build or run time. The icons (ui7: the filled rounded set "B", `assets/icons`)
were drawn for Ergaster and carry the repository's licence; they are compiled
into a C table by `tools/generate_icons.py` (standard-library Python, at build
time) and rasterised by `src/ui/icons.c`. There is no icon runtime dependency or
new UI framework.

Inter Medium and SemiBold are the static instances from the official Inter v4.1 release (`extras/ttf/`), added on 17 Dec 2026 so the UI's medium and semibold weights are real outlines, not synthesised; same SIL OFL 1.1 licence (`assets/fonts/Inter-OFL.txt`), pinned in `third_party/typography.json`.


Phase 8: **no dependency additions or upgrades**. Thermal graph, matrix-free PCG,
backward Euler, resistance feedback, field colors and tests are project-owned
C17. The Phase 7 Inter/Roboto Mono, stb_truetype, 36 icons, themes and pinned Sokol
boundary are retained. No AI models, thermal libraries, FEM or CFD dependencies
were downloaded. NASA references in THERMAL.md describe the model family; no
third-party implementation was copied.

## Phase 9

No new production or test dependency. Meshing, CSR assembly, Jacobi-PCG, modal
inverse iteration and result encoding are project-owned C17. No external FEM,
mesher, sparse solver or eigensolver is linked. Existing Sokol/fonts/icons remain
pinned and unchanged. Primary mathematical references are linked in structural
and modal documentation; no reference implementation is a runtime dependency.

## Phase 10

No new production or development runtime dependency. CSR/CG/IC(0), network LU
assembly, MAC projection, thermal transport and visualization are project-owned.
No external CFD framework is linked or required. Selected Ghia et al. (1982)
benchmark numerical facts are recorded with citation, not a runtime dependency.
Vendored platform/UI/font revisions are unchanged.

Phase 11 adds no production dependencies. All T10, heat FEM, GMRES/ILU, 3D MAC,
limited transport, coupling and verification implementations are project owned.
The existing contained ngspice 42 development oracle is reused unchanged; see
its earlier exact-source/license entry. No AI model, GPU solver or platform toolkit
was installed or downloaded. Sokol/font/icon dependencies retain their pins.

Phase 12 optional numerical CUDA build: NVIDIA CUDA runtime/toolchain, detected
13.0 V13.0.88 on this DGX (driver 580.178.04). System-installed, not vendored or
redistributed. CPU-only and macOS builds do not link it. No cuBLAS/cuSPARSE,
Thrust, external scientific package or production dependency besides optional
CUDA was added. Compute Sanitizer/nsys/ncu are development tools only.

The CUDA binary additionally links the host C++ standard runtime (`libstdc++.so.6`
and `libgcc_s.so.1` on this Linux toolchain) across the isolated CUDA/C++ boundary.
They are not new numerical libraries and CPU-only binaries do not acquire this
CUDA dependency. The installed runtime is `libcudart.so.13`.
