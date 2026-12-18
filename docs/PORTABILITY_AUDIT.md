# Phase 6 portability audit

Baseline: `068ab785d506d19f13f21c590dbebe8510a9d8fd`, clean `main` on
Linux ARM64. Audit covers project-owned src/include, Makefile, tests/tools and
pinned Sokol headers. Categories follow the Phase 6 request.

| Category | Finding | Resolution plan |
|---|---|---|
| A core dependency | No X11/GLX in scientific core; scattered monotonic clocks | Central timing service; retain numerical simulation clocks |
| B Linux implementation | native.c includes Xlib/GL, DISPLAY probing and GL framebuffer readback | Split native GPU/window boundary from Linux diagnostics/readback |
| C build | GNU soname linker options, sysroot include, C-only Sokol, GNU ld --wrap fault tests | OS-selected libraries/Objective-C and portable fault-object instrumentation |
| D paths | GUI .local paths; cloud helper relative to cwd; fixture absolute /data/lab | Central state/resource discovery, development overrides, relative test resources |
| E process/socket | POSIX fork/exec, poll, flock portable; MSG_NOSIGNAL and fixed sun_path sizes differ | Narrow POSIX process/send helpers, SO_NOSIGPIPE on Darwin; actual sockaddr capacity |
| F input | framebuffer coordinates used as UI units; Ctrl literals; ASCII entry/backspace | Logical/framebuffer metrics, semantic shortcuts, UTF-8 codepoint input |
| G GPU | GL330 shader literals and framebuffer reads; CPU clip depth [-1,1] | One generated shader definition, GL/MSL outputs, Metal depth conversion in adapter |
| H tests | Xvfb Linux-only; GNU allocation wrapping; absolute fixture executable | Separate native Darwin harness, portable fault injection, resource-safe fixtures |
| D persistence | Text versioned fields and explicit LE binary64 already implemented | Retain format, add byte/Unicode/CRLF/golden checks |
| A text | Name validator and tokenizer reject all non-ASCII bytes | Validate UTF-8 rather than reject Unicode; retain bounded byte capacities |
| E atomic save | openat, fsync, renameat, directory fsync, flock | Retain POSIX design; Darwin full file sync helper, directory sync failures reported |
| C compiler | C17, _POSIX_C_SOURCE, locale_t, few POSIX feature macros | Apple Clang build flags; no fake SDK compilation |

Pinned Sokol `401f21f8b7039258c35fef75c11d9a8a0e616771` already contains
macOS Cocoa/Metal, SOKOL_NO_ENTRY/sapp_run, framebuffer/dpi metrics, native text
and modifier events, clipboard, and Metal shader entry points. No upgrade is
needed. Its implementation must compile as Objective-C on Darwin. Sokol event
mouse coordinates are framebuffer pixels; Ergaster will convert exactly once.

Portable POSIX file, locale, socket and polling code is retained where applicable.
No epoll, /proc dependency, CUDA, pthread-owned project mutations or OS headers
in CAD/solver/UI widgets were found. Provider workers are child processes;
project and native UI work remains on the authoritative main thread.

This is an audit, not a native Mac build result. Native Cocoa/Metal compilation,
Apple Clang/linking, Retina, filesystem durability and interaction must be
validated on the Mac using MACOS_VALIDATION_PLAN.md.


Implementation follow-up: the categories above are now isolated/tested on Linux.
A second lifecycle audit found that Sokol's Cocoa `NSApp run` never returns;
application/provider/socket cleanup and acceptance reporting therefore moved to
the shared Sokol cleanup callback rather than code after sapp_run. Failure status
is explicitly propagated for future native acceptance. This source fix still
requires the Mac-native shutdown/leak check.
