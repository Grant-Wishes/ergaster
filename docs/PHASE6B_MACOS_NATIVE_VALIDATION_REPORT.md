# Phase 6B — Native macOS validation

Date: 2026-10-13. First genuine native macOS validation, performed on the user's
Apple Silicon Mac. The application was compiled, launched and exercised with
real Cocoa windows and the Metal backend. No software renderer substituted for
Metal. The app is ready for user hands-on testing on the tested 1× displays.

**Remaining hardware gate: real Retina/2× validation is NOT VERIFIED.** Both
connected monitors reported 1920×1080 at 1×. Logical/framebuffer conversion tests
pass, but those tests do not establish correct operation on a real HiDPI display.
This report does not claim completion of the full Retina hardware matrix.

## HOST

| Item | Observed result |
| --- | --- |
| OS | Darwin; macOS 27.0.1, build 26A434 |
| Processor / architecture | Apple M4 / native arm64 |
| Compiler | Apple Clang 21.0.0, clang-2100.3.34.2; arm64-apple-darwin27.0.0 |
| Developer tools | `/Library/Developer/CommandLineTools`; native MacOSX SDK |
| GPU | Apple M4, 10 GPU cores; system reports Metal 4 support |
| Actual application backend | `GPU: Metal / Apple M4` |
| Displays | Two external 1920×1080 displays, both 1× |
| Initial Git state | `main`, clean; `6ad5717ffcc9b0a74f0bf8d7b49daf14fbfde793` |

The starting commit matched the verified Phase 6 handoff. Only relevant
OS/compiler/GPU/display information was collected. No personal machine identifier
is needed for this report. Standalone `xcrun metal` was unavailable; the existing
runtime MSL compilation path successfully created and used the Metal resources.
No Homebrew packages, SDK downloads, Rosetta or new framework dependencies were used.

## BUILD

Read the prepared validation script, macOS guide, validation plan and historical
Phase 6 preparation report before running the native sequence. The final clean
run of `tools/validate_macos.sh` exited 0 after the fixes below. It cleaned `build/`
and built release, debug, tests, ASan/UBSan executables and `Ergaster.app` with
the existing Makefile, Apple Clang, vendored Sokol and native Apple frameworks.

| Build/check | Result |
| --- | --- |
| Release, native arm64 | PASS |
| Debug, native arm64 | PASS |
| All 28 C test executables in each release/debug/sanitize configuration | PASS |
| Generated shaders and platform-header boundaries | PASS |
| Pinned vendor integrity | PASS; Sokol 401f21f8b7039258c35fef75c11d9a8a0e616771 unchanged |
| Release and sanitized protocol, frozen API compatibility and golden fixture | PASS |
| Local/OpenAI/Anthropic provider contract tests | PASS; synthetic transports |
| Application bundle | PASS; both bundled executables are arm64 |

Final automated evidence: `.local/phase6b/validation-final-save.log` and
`.local/phase6b/native-sanitizers-final.log`. Logs, screenshots, test projects and
session artifacts are deliberately ignored local evidence, not product files.

The bundle launched normally through macOS `open` with an explicit project path
containing spaces and Unicode. The bundled labctl and provider helper also ran
from `/private/tmp`. Explicitly empty synthetic provider credentials produced
`CREDENTIALS_NOT_CONFIGURED` without a network request. The main application
started and remained usable with no model or cloud provider configured.
Linked libraries were native Apple/system libraries. Distribution signing,
notarization, App Store work and document associations were outside this phase.

## METAL

**PASS.** All five prepared acceptance modes ran in real Cocoa/Metal windows:

| Native mode | Checks | Release | ASan + UBSan |
| --- | ---: | --- | --- |
| Foundation | 31 | PASS | PASS |
| CAD | 46 | PASS | PASS |
| Mechanics | 57 | PASS | PASS |
| Electronics | 109 | PASS | PASS |
| Agent | 14 | PASS | PASS |

The script runs the sanitized Agent mode; the other four were additionally run
with the final sanitized executable. The Metal-specific frame check validates
resource creation and submitted drawing. It intentionally performs no fake
pixel readback from Sokol's framebuffer-only drawable. Native check totals differ
from the GL path because its pixel checks are different; no assertion was removed.

Separate native UI observations confirmed shaded CAD solids, grid, colored axes,
depth, visible selection and semantic picking. A picked arm surface selected its
corresponding feature. Window zoom resized content from 1280×800 to 1920×922;
layout, geometry and picking remained aligned. Minimize/restore also continued
rendering. Screenshots: `.local/phase6b/native-resized.png`, `native-agent.png`
and `native-final.png`.

## RETINA

**NOT VERIFIED on real 2× hardware.** Startup reported logical 1280×800 and
framebuffer 1280×800, scale 1×1. Both available displays were 1×. The user confirmed
two monitors were connected; that does not establish HiDPI capability.
Shared platform tests cover logical/framebuffer transforms and input at scaled
metrics, but they are not counted as physical Retina validation. Moving a window
between 1× and 2× displays remains an open check.

## INPUT

**PASS for the exercised mouse, keyboard and Command workflows.** Native UI
automation exercised real left-button selection, scroll zoom, inspector/console
focus, Enter, Tab, Escape, text editing and window resizing. Command-Z and
Shift-Command-Z undid/redid the externally committed CAD parameter; Command-S
saved it. Command-A/C/V operated in the controller source editor. The CODE hint
now displays CMD+A on Mac and retains CTRL+A on Linux.

The prepared in-app event harness verified orbit and pan. UI automation only
supported left-button drags, so physical right/middle-button dragging was checked
by the user, who reported: "Right, left and middle mouse buttons work, from what
I could test." This is attributed user confirmation, not a claimed automated
physical right/middle drag. Trackpad-specific gestures were not separately tested.

Full Unicode clipboard input, accented Latin entry and deletion of an emoji
codepoint were exercised. The final text `Pièce μ 工程 🔧 — Native Mac` survived
Enter followed immediately by Command-S, native Reload and API inspection.
The existing small font displays unsupported glyphs as placeholders. Full
non-Latin direct keyboard delivery, IME composition and grapheme shaping are not
certified; an automated direct-typing attempt did not deliver all non-Latin text.

## UI

BUILD, WIRE, CODE, SIMULATE, ANALYZE and AGENT were exercised through the native
acceptance runs and targeted real-window interactions. AGENT showed the external
session, its tool timeline, two completed experiments and review state. A rejected
second draft correctly left the committed model unchanged.

Two usability defects were fixed: Save was ignored while an applied field retained
focus, and the generic camera hint overlapped AGENT pagination. A subsequent rapid
Enter/Command-S check exposed event/frame ordering: saving immediately could write
the previous value. Save now runs after pending UI commands and CAD reevaluation;
failed pending edits cancel the queued save instead of being hidden by success.
The regression asserts both persisted success and preservation after an invalid edit.

## CAD

**PASS.** The real native CAD acceptance created a Part and Sketch, drew and
dimensioned a rectangle/circles, bound a named length parameter, constrained a
diameter, extruded the profile and checked its analytic volume. It created an XZ
sketch and revolved a shaft, checked its analytic volume, edited parameters,
verified reevaluation, transactions, Undo/Redo, semantic picking and measurements,
then saved/reloaded stable IDs, parameters and geometry. Pattern and STL checks
also passed. Headless native CAD suites independently covered constraints,
profiles, curved geometry, failures and persistence.

## MECHANICS

**PASS.** Native regression covered materials, analytic mass/inertia, all collider
shape pairs, contacts, joints, broadphase, experiments and failure paths. The
motorized-arm acceptance changed a parameter, regenerated mass/inertia/collision
geometry and compared immutable experiments; reported arm angles were -0.7 and
0.64023322 rad. A two-second wheeled assembly reported joint error
2.8221329e-7 m and penetration 1.0206935e-5 m, within existing assertions.

Apple Clang exposed an EPA face-winding defect when the origin lay on a simplex
face. The shared correction orients faces against an interior tetrahedron point;
it does not disable fused arithmetic or relax convergence. Added 18 symmetric,
perturbed and reversed-order pairs check contacts and analytic 0.3 m penetration
within 1e-6 m. All original shape-pair tests also pass.

## ELECTRONICS

**PASS.** Native tests covered circuit graph/history and v4 persistence, DC/MNA,
pivoted solves, RC/RL/RLC methods, nonlinear devices, adaptive rejection/reset,
sources/switches, failure injection and model-card/SPICE handling. Controller
compiler/VM, GPIO/PWM timing, ADC, comparators, reset and deterministic timing passed.
The test helper named `signal` was renamed to avoid Apple's system declaration;
production controller behavior was unchanged.

## MULTIPHYSICS

**PASS.** The prepared controlled-arm and driven-rover systems ran natively.
At 3 s the controlled arm reported angle 0.330375265 rad, angular speed
-0.0208443344 rad/s and motor current -1.18221895 A. Changing arm length from
0.3 to 0.4 m changed mass from 0.18 to 0.24 kg and final current by -0.679063668 A.
The battery rerun changed voltage RMS from 11.9402467 to 8.95533471 V.

At 1 s the rover position was approximately (-0.317199, -0.000445615, 0.122978) m,
wheel speeds 6.70443/6.79474 rad/s, penetration 4.98359e-6 m and joint error
2.00108e-8 m. Existing numerical, energy, contact and immutable-result assertions
passed. The Linux golden comparison below supplies the cross-platform tolerance
check; these rounded diagnostics are not newly recorded baselines.

## AGENT API

**PASS.** Engineering API v1, stdio, Unix sockets, labctl, 126-tool discovery,
draft/validate/experiment/compare/commit/discard and revision/permission checks ran
on macOS. Frozen compatibility, malformed-frame survival, disconnect, ownership
and runtime tests passed. The live GUI socket was mode 0600 and normal application
close removed it. Native process spawning and deterministic provider fixtures ran.

Darwin can return EPIPE/ECONNRESET/ENOTCONN when the server closes malformed input
during `sendall`. The protocol test now accepts only those disconnect errors and
still immediately proves server health with a valid request. Other errors and
all original protocol assertions remain failures.

No MCP was used. No local model was downloaded and no OpenAI/Anthropic key was
requested. Local-provider architecture and both cloud contracts remain available;
synthetic contract tests passed, live provider tests were intentionally not run.

## CODEX EXTERNAL TEST

**PASS — actual local Codex acting through public labctl only.** A disposable copy
of the Linux fixture was opened in the native GUI. All engineering mutations in
this workflow went through the public API, without modifying project internals.

1. Discovered API/tools, created a session, inspected the live project and
   `arm_length` parameter 10 (300 mm).
2. Ran a baseline experiment, created a draft, changed length to 320 mm, validated
   it and ran a candidate experiment. Each used 200 steps and stride 10, with
   zero warnings.
3. Discovered joint-position channel 49 (source 17, kind 30), inspected statistics
   and compared results: final angle 0.23146120230458372 → 0.2317840957115474 rad;
   final difference 0.00032289340696367574 rad; RMS difference -0.002751026911712265 rad.
4. Inspected the single-parameter diff, committed, inspected 0.32 SI and saved.
5. Created a 330 mm draft and discarded it; live value remained 320 mm.
6. Observed 320 mm bounds and 192000 mm³ volume in the GUI. Real Command-Z restored
   300 mm / 180000 mm³; Shift-Command-Z restored 320 mm / 192000 mm³; Command-S saved.

Evidence: `.local/phase6b/codex-discovery.json`, `codex-transcript.jsonl` and
`codex-external.log`. Session credentials remain in ignored local evidence, not
this report. After the final rebuild, a separate public-API inspection of the
native reloaded project confirmed both the Unicode UI edit and the same 320 mm
parameter (`final-reload-api.json`).

## PERSISTENCE

**PASS.** Linux-created Unicode v4 golden manifests saved byte-identically on
macOS. Native CAD save/reload, public API save, real Command-S and native Reload
preserved IDs, names, parameters and geometry. The final rapid Enter/Command-S
case was verified against the saved manifest and the reloaded live API model.

Atomic-save/failure-injection and ownership/alias-lock tests passed. An additional
real read-only-directory save returned IO_ERROR, preserved the original manifest
and left no temporary manifest. Successful native saves used the existing Darwin
F_FULLFSYNC/directory-sync path without suppressing its failures. This is not a
physical power-cut test. A Mac-saved project was not transferred back to a live
Linux machine during this phase; the Linux-to-Mac fixture and wire-format checks
were performed locally with unchanged expectations.

## CROSS-PLATFORM NUMERICS

**PASS.** The unchanged golden test compared 25 scalar statistics with the existing
0.2% relative or 1e-5 absolute tolerance (`math.isclose`, whichever bound is larger).
No `--record`, fixture rewrite or requirement for solver bit identity was used.

| Largest deviation | Expected | Mac result | Difference | Allowed bound |
| --- | ---: | ---: | ---: | ---: |
| Absolute: joint-velocity RMS, rad/s | 2.406454076839663 | 2.4064540768397076 | 4.440892098500626e-14 | 0.0048129081536793265 |
| Relative: back-EMF final, V | 0.4822926019084992 | 0.48229260190851453 | 1.532107773982716e-14 | 0.0009645852038169984 |

Largest relative difference was 3.1767183819945643e-14 as a fraction
(3.1767183819945643e-12%). Final battery voltage was exactly equal at
11.99997817388302 V. Independent Python decoding verified the binary magic/header,
122 channels × 21 samples, little-endian binary64 layout, finite values and time
coordinates. Both release and sanitizer golden runs passed. Detailed scalar
evidence is `.local/phase6b/numerical-deviations.json`.

## SANITIZERS

**ASAN PASS; UBSAN PASS.** Apple Clang's combined address/undefined instrumentation
ran all 28 C executables, public protocol/compatibility/golden workflows and all
five real Metal acceptance modes. `halt_on_error=1` was set for both runtimes;
UBSan stack traces were enabled. No sanitizer suppression, warning relaxation,
floating-point flag workaround or test-tolerance relaxation was introduced.
LeakSanitizer/ThreadSanitizer were not separately certified.

## FIXES MADE

| Commit | Fix |
| --- | --- |
| `9901efba7e811b80befbda4a6e98baa675b48828` | Use pinned Sokol's `sapp_get_environment().metal.device`; rename conflicting controller test helper; tolerate only legitimate Darwin malformed-frame disconnect outcomes while retaining health checks. |
| `8646cd17074b1ff5690315605a755d27fea926f6` | Fix shared EPA face orientation near origin faces; add analytic contact regression coverage. |
| `75c911810063e0a1bde974c9484086ee08bcb97c` | Preserve focused/queued Save ordering and error reporting; display platform-correct shortcut hints; remove overlapping AGENT camera hint; update validated renderer label. |

All fixes remain in the existing shared/platform boundaries. No macOS copies of
core subsystems, vendor changes, new renderer/UI framework or scientific features
were added.

## KNOWN LIMITATIONS

- Real Retina/2× and mixed-scale display transitions remain unverified; available
  monitors only provided 1×. No display configuration was changed to imply a pass.
- Complex Unicode shaping, IME composition and full non-Latin direct typing are
  not certified. UTF-8 storage, clipboard, codepoint deletion and persistence pass;
  unsupported glyphs remain visible placeholders.
- Physical right/middle mouse confirmation is user supplied; trackpad-specific
  gestures were not separately tested. Custom UI lacks per-control accessibility
  semantics; coordinate automation and screenshots supplied the native UI evidence.
- Metal appearance was observed in screenshots; no automated Metal pixel readback
  was added. Only this Mac/OS/GPU configuration was run, not the minimum-OS matrix.
- Live cloud/model testing, Keychain integration, signing/notarization, Finder
  document associations, physical power-loss durability and Mac-to-Linux return
  execution are not claimed. Keychain remains an explicitly unavailable seam.

## GIT

Stayed on `main`; baseline history was preserved. Three fix commits above are
followed by `docs: record Phase 6B native macOS validation`, containing this report
and current-status documentation. The source validated by the final clean run is
`75c911810063e0a1bde974c9484086ee08bcb97c`; the following commit changes documentation
only. Resolve the report commit with:

```sh
git log -1 --format='%H' -- docs/PHASE6B_MACOS_NATIVE_VALIDATION_REPORT.md
```

Final handoff verifies a clean tracked working tree; ignored builds and local
evidence remain available. The final response records the exact final commit hash.
Phases 1, 2, 3, 4 and 5 regressions all PASS natively. **MACOS APP READY FOR USER
HANDS-ON TEST: YES on the tested 1× displays, with the Retina gate still open.**
No subsequent product-development phase was started.
