# Native Mac validation and finalization plan

Current status: **PERFORMED ON APPLE M4 / macOS 27.0.1**, with the real Retina/2×
display gate still open. See [Phase 6B results](PHASE6B_MACOS_NATIVE_VALIDATION_REPORT.md)
for completed checks and remaining limits. This checklist remains reusable;
Linux Clang, source inspection, mocks and dry-run Makefiles are not native evidence.

1. Transfer the verified bundle/repository with Git history (MACOS.md and
   DEVELOPMENT.md). Record commit and `uname -sm`, `xcrun clang --version`,
   `build/release/labctl system-info`. Do not record private machine identifiers.
2. Verify Darwin/arm64, Command Line Tools, Python 3 for development scripts,
   and a logged-in graphical session. Run `tools/validate_macos.sh`; retain logs
   under `.local/` (the script cleans `build/`). It builds release/debug, runs every C suite and ASan/UBSan, checks
   protocol/provider contracts/golden fixture, builds the bundle and exercises
   native acceptance. Investigate compiler/linker/runtime failures without
   blanket warning or sanitizer suppression.
3. Launch the bundle both from `open` and its executable, including a project
   path with spaces/non-ASCII. Confirm Metal diagnostics and resource creation.
   Manually check shaded geometry, edges, depth, grid, selection and UI pixels;
   native Metal frame submission alone is not an appearance check.
4. On Retina, verify readable layout at scale 2, correct click/pick alignment,
   resizing/minimize/restore and moving between displays if available. Compare
   logical and framebuffer sizes in startup diagnostics. Test mouse buttons,
   trackpad scroll, orbit/pan/zoom, focus loss and resize.
5. Verify Command-Z, Shift-Command-Z, Command-S, Command-A, copy/paste in CODE,
   console and AGENT. Test UTF-8 names, emoji codepoint deletion, file paths and
   ordinary text input. Unsupported glyphs must be visible placeholders and
   bytes must survive save/reload. Record IME behavior honestly; no complex-text
   engine is implemented.
6. BUILD: create/edit Part, Sketch, profile/holes, Extrude and Revolve; inspect
   measurements, upstream reevaluation, undo/redo and save/reload.
7. SIMULATE: run the jointed arm; verify materials/mass, contacts, pause/step/reset
   and immutable experiments. WIRE/CODE: load controlled arm and two-wheel rover,
   inspect motor/controller values, run and plot cross-domain channels.
8. AGENT: start with zero provider/key configured. Verify all manual workspaces
   work offline. Run deterministic local process fixture; Preview/Apply/Reject
   and undo/redo. Test stdio and live GUI Unix socket through a separate labctl
   client, including revision conflict, disconnection, permissions and audit.
   Optionally use current Codex through only that public interface. No paid
   model request, download or cloud key is needed.
9. Run `python3 tests/test_portable_golden.py` without `--record`. Linux-created
   v4 manifest must round-trip byte-identically; scalar statistics use documented
   0.2% relative / 1e-5 absolute envelopes. Also run the frozen API corpus. Do not
   overwrite expectations to conceal a difference. Native Metal shader effects
   must not change authoritative CPU measurements.
10. Save a copy on Mac and transfer that tracked-format project back to Linux
    for load/round-trip comparison. Keep result byte-order/header checks. Test
    atomic saves, ownership lock contention, file-sync errors and read-only
    directories on the actual Mac filesystem. F_FULLFSYNC/directory fsync are
    explicit durability gates, not ignored errors.
11. Test provider helper from the bundle while cwd is unrelated to the repo;
    LAB_PYTHON and resource overrides; missing Python/cloud credentials must
    fail only the optional provider. Check Unix socket mode 0600 and no public
    listener. Validate path-length diagnostics and cleanup after normal close.
12. Record native evidence and remaining defects in a follow-up report. Only
    after those checks may native macOS status change from unvalidated. Do not
    start another scientific sector as part of finalization.

Phase 6B additionally used local native UI automation for real keyboard, clipboard,
selection and window checks, plus user confirmation of physical mouse buttons.
No Xvfb, remote Mac, unofficial SDK, Rosetta, model integration or
signing/notarization was used.

## Phase 8 additions (awaiting native Mac validation)

Run the three thermal C suites through `make test`/`make sanitize`, then
`python3 tests/test_thermal_agent.py build/release/labctl` and its sanitized
equivalent. Run `python3 tools/run_native_macos.py build/release/lab
--thermal-acceptance` as one command; repeat with build/sanitize/lab. Check the
Thermal Inspector, Kelvin/unit edits, hottest-node color mapping/legend, attached
node markers, Dark/Light appearance, and temperature/current plots interactively.
Thermal and coupled numerical tolerances are documented in VALIDATION.md. The
DGX Phase 8 run does not establish a new macOS runtime PASS.

## Deferred Phase 9 structural checks

Phase 9 was developed/validated on DGX Linux, without a dedicated Mac cycle.
During the next native validation, run the full suite plus `make test-structural test-structural-failures`, `make bench-structural`, and
`python3 tests/test_structural_agent.py build/release/labctl`. Check the native
Structural controls in SIMULATE/ANALYZE, N/Pa/mm/GPa Inspector entries, mesh edges,
raw stress maps, legend, deformation scale, reactions and animated modal shapes
in both themes. Load a Linux v6 project and frozen FEM result, then save/reopen.
Use the numerical tolerances in VALIDATION.md; do not require bit-identical
floating point or infer Mac success from the Linux validation harness.
