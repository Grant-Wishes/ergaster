# Phase 16.1 — UI/UX product hardening

Baseline: native Mac repository `laboratory-phase15`, `main`, accepted Phase 16
commit `4f53a7528636929b950c7a259fa80555095e3127`.
Primary specification: [independent external review](UI_UX_EXTERNAL_REVIEW.md),
read before implementation and preserved verbatim in commit `fdf5eaf`.
The review was the only initial uncommitted file.

## Scope and implementation

The six workspaces, three-column shell, custom C UI, Sokol/Metal renderer,
Inter/Roboto Mono, System/Dark/Light appearances and hidden console remain.
No production dependency, solver mathematics, numerical tolerance, unsupported
regime check or project/result format was changed. The Engineering API remains
v2-only. Its schema fingerprint changes only for improved catalog descriptions;
there is no legacy compatibility layer.

| External-review item / task | Implementation |
|---|---|
| 1. Viewport clipping | Clip generated triangles against all four canvas edges, including circles, lines and scientific overlays. Intersect field/text clips with their owner. Structural and CFD model regions reserve space for legends and history. |
| 2. Startup/socket | Recover a refused, same-owner Unix socket after rechecking its inode; preserve live listeners, files and symlinks. Fatal native initialization errors show a Cocoa alert. |
| 3. Engineering fields | Shared renderer reads existing generated record catalogs and the API's enum descriptions. Version/identity fields are hidden; enums and references are named controls; support masks are X/Y/Z toggles. Field descriptions supply units and tooltips. |
| 4. Quantities | Shared engineering formatter, approximately four significant digits, SI prefixes, common-prefix ranges, finite-value handling and guarded percentage changes. Used by scientific fields, summaries, probes, legends, convergence and experiment statistics. Editing retains full underlying precision. |
| 5. FEM/CFD layout | Existing LabLayout cells replace dense toolbar rows; model, legend, history and comparison regions have separate vertical space. Concise labels have wrapped tooltips. |
| 6. Dark affordance | Buttons have visible surfaces and borders in Dark and Light, plus existing selection/hover states. |
| 7. Packaging | Replace bundle executables using new inodes and atomic rename before signing and verifying the complete development bundle. |
| 8. Domains | Mechanics / Structural / Thermal / Fluids occupy the same selected-control row in Simulate and Analyze. All four existing domains are available; unavailable actions use disabled controls. |
| 9. Structural workflow | Study → Material → Supports → Loads → Mesh → Solve → Verify, with completion indicators. Region, heat, nonlinear, J2, properties, load paths and contact remain under Advanced. |
| 10. Workspace roles | Simulate exposes setup/run controls; Analyze exposes result inspection, comparison, probing and numerical verification, with a route back to setup. |
| 11. Scientific graphics | Quantity/unit legends with three useful values; shared nice-number axes for experiment, CFD residual and nonlinear history plots. History docks no longer obscure the 3D model. |
| 12. Warnings | Proportional, wrapped warning callouts with icon and state/count; Numerical Quality preserves all scientific warnings and can scroll long evidence. |
| 13. Saved runs | Entering Analyze loads existing saved experiments automatically; the empty state is shown only when none are loaded. |
| 14. Result identity | Experiment labels combine domain, stable sequence and recorded duration; tooltips retain source revision and sample count. Structural results identify study/revision; CFD snapshots identify model, grid and time. Immutable records are unchanged. |
| 15. Agent review | Engineering changes are the default view: named fields, Before/Candidate values and numerical evidence precede the operation history. Timeline scrolls; Apply/Reject respect candidate state and Apply also checks validity, revision and completed evidence. |
| 16. Names | Parts, joints, actuators, devices, sensors, nets, sketch elements, constraints, surfaces and references use semantic names/types. Raw identities remain in API/console or reference tooltips. Routine successful-command chatter becomes Ready. |
| 17. Readability | Shared text rendering enforces a 13 px floor; field hints, warnings, legends, probes, code gutter and wire pins use the existing proportional/monospace fonts. |
| 18. Controls | WIRE offers a palette of supported devices. Assigned Part material/density and the collapsed New material form are distinct. |
| 19. Text | DC/GPIO/ADC/PWM/DAC/I/O and Export STL naming; sentence-case actions and displayed Agent states. |
| 20. CFD | Preserve physical domain aspect ratio, add velocity arrowheads and hide intrusive structural node overlays by default. |
| 21. CODE | Enter inserts a newline; Cmd+Enter validates. Built-in controller input/output/math/state reference occupies the Inspector. |
| 22. WIRE | First-open fit, readable pin numbers, labels separated from values, distinct net section. |
| 23. Agent cleanup | Provider-specific configuration fields, scrollable Timeline, Copy API path instead of exposed socket path. |
| 24. Result files | Filename/action controls with Store/Load/Copy or Location details instead of a long absolute path as the principal control. |
| 25. Plots | Shared nice-number ticks and an explicit message when compared curves coincide within display precision. Near-zero percentage references produce n/a. |

## Shared implementation and integrity

`src/app/engineering_fields.c` uses `AgentRecord` / `AgentField` metadata already
used by API discovery. Domain catalogs remain generated and generator checks
remain mandatory. Reference targets and enum descriptions were clarified in the
source catalogs, not copied into a second UI schema. Context-dependent units
(such as pressure versus force loads and radiation emissivity) respect the
existing engineering types. The existing electrical parameter-name catalog now
also supplies units and named battery/bridge/switch choices; its console names
and parameter ordering are unchanged. No separate UI-only parameter table was
introduced. Field edits still go through Command Core.

`lab_format_quantity`, `lab_format_quantity_range`, `lab_format_percent_change`
and `lab_plot_tick_step` are shared design-layer functions. Examples covered by
assertions include 250000000 Pa → 250 MPa and 0.0000021 m → 2.1 µm. Invalid or
nonfinite input is not silently converted into a valid engineering value.
Near-zero reference changes are n/a; exceptionally large finite changes have a
truthful bounded label rather than a screen-filling percentage.

The Agent draft → review → Apply/Reject barrier is retained. Changes to the
live project remain one undoable operation. A new draft following an applied
session correctly returns to Ready. The native acceptance waits for the next
rendered frame before interacting with a newly enabled review control.

## Startup and packaging acceptance

The orphan recovery path checks file type and effective owner, probes the
listener nonblockingly, accepts only connection-refused as orphan evidence,
then verifies device/inode identity before unlinking. Socket creation uses a
restrictive mask. Active listeners, symlinks and regular files are never removed.

The macOS error path initializes the native application before displaying its
critical alert, including failures that happen before Sokol starts. The actual
alert was inspected and dismissed; the process then exited with failure status.

| Required case | Evidence |
|---|---|
| A. Normal launch | Real packaged Cocoa/Metal app opened the representative project and served API v2. |
| B. Unclean termination | SIGKILL left the Unix socket on disk. |
| C. Recovery | Next native launch accepted API requests through the recovered socket. |
| D. Visible fatal error | A regular-file blocker at the requested socket path produced the native error alert; the file remained intact. |
| E. Repackage while running | Packaging completed while the old native executable was mapped; deep/strict signature verification passed. |
| F. Launch after packaging | Replacement bundle relaunched successfully and opened the project. |

Executable replacement uses a temporary copy and `os.replace`, so a running
process retains its original inode. The final complete bundle is ad-hoc signed
and verified. This is a local development bundle, not a distribution signing or
notarization claim.

Local diagnostics: `.local/phase16-uiux-hardening/startup-check.json`,
`startup-error.png`, `package-running-delivery.log`, `package-delivery.log`.
The final `5ed2454` release bundle was rebuilt while open, verified with
`codesign --verify --deep --strict`, closed, relaunched and visually inspected.
`labctl system-info` confirmed macOS arm64, Sokol/Metal, Engineering API v2
and document read/write version 11.

## Screenshot-driven native QA

Implementation was repeatedly built, packaged, launched and inspected through
actual screenshots of `Ergaster.app`, rather than an HTML/mock frontend.
Iterations corrected toolbar collisions, CFD legend/model overlap, raw field
presentation, fit/zoom, Agent diff/evidence spacing and tooltip truncation.
An extreme zoom with FEM nodes enabled confirmed that viewport geometry is
clipped at all four edges without painting across either side panel.

BUILD, WIRE, CODE, Structural Simulate, CFD Simulate, Structural Analyze,
experiment Analyze and Agent review were inspected in Dark and Light. The
CFD Analyze view and Numerical Quality were also inspected. Automated native
acceptance additionally covers System appearance.

The compact committed review set is in [ui-ux-phase16-1](ui-ux-phase16-1/):

- [BUILD / Light](ui-ux-phase16-1/build-light.jpg)
- [WIRE / Dark](ui-ux-phase16-1/wire-dark.jpg)
- [CODE / Light](ui-ux-phase16-1/code-light.jpg)
- [Structural setup / Dark](ui-ux-phase16-1/structural-setup-dark.jpg)
- [Structural Analyze / Light](ui-ux-phase16-1/structural-analyze-light.jpg)
- [CFD Analyze / Light](ui-ux-phase16-1/cfd-analyze-light.jpg)
- [Saved experiments / Dark](ui-ux-phase16-1/experiments-dark.jpg)
- [Agent review / Dark](ui-ux-phase16-1/agent-review-dark.jpg)
- [Numerical Quality / Dark](ui-ux-phase16-1/numerical-quality-dark.jpg)
- [Fatal startup alert](ui-ux-phase16-1/startup-error.jpg)

Thirty saved captures document the implementation iterations; ten are retained
in the committed review set. The additional Mechanics joint-name/quantity view
was also inspected (`final-mechanics-names-dark.jpg` in the local work folder).

Intermediate and additional Dark/Light screenshots remain ignored under
`.local/phase16-uiux-hardening/`; they are not all added to history.

## Regression and active public workflow

Final matrix: **PASS, 90/90 gates** on implementation commit `5ed24545fcc4d09a509ee4d9b9912e879d9303a5`.
All records match the current source fingerprint
`0c2922aea7764fb2fff8ac9040e129b53fa51d947ab5b00541776be09daa08d5`.
The durable [validation evidence](ui-ux-phase16-1/validation.json) records every
gate and elapsed time; full logs remain in ignored `build/current-macos-*.log`.

- Release, Debug and combined ASan/UBSan: 62 C test executables per configuration.
- Thirteen public/API workflow suites per configuration: 39 passes.
- Forty actual native acceptance runs: all eight families in Dark, Light and
  System for Release, plus Dark for Debug and the sanitized build.
- Eight portability, vendor, shader and generated-catalog checks.
- ASan ran with `detect_stack_use_after_return=1`; UBSan ran with
  `halt_on_error=1`. The runner also rejects sanitizer diagnostics regardless
  of exit status. No sanitizer diagnostic was present in the final logs.

An initial full run exposed an obsolete UI assertion that required the literal
`OK:` status prefix. It now checks the success/error state while retaining the
saved-value, focus and failed-save assertions. Native acceptance interactions
were updated for named enum buttons, the device palette, fitted schematic
coordinates and the next-frame availability of review actions. No numerical
assertion, tolerance, validation gate or unsupported-regime test was relaxed.
Interrupted iteration runs are not counted as final validation. An additional
assertion verifies that joint labels resolve rigid-body references to Part names
(`Arm / Base`), rather than treating body IDs as entity IDs.

A live workflow attempt reached its polling timeout with 1,144 simulation steps
still pending while the 3D workspace and regression were active. Status remained
OK with zero warnings. The final repeat used the Agent view and a longer polling
budget; step counts, scientific criteria and tolerances were unchanged. Only the
completed repeat is reported as the final public-workflow PASS.

The independent live-client workflow used only the current public API v2 over
the real native app's Unix socket. Its two sessions inspected 238 discoverable
tools, ran structural A/B plus three-level verification and immutable coupled
motor/cooling experiments, then exercised commit, undo, redo and discard.

The reviewed bracket change was 12.3 mm → 12.2 mm. Mass changed from
0.14391 kg to 0.14274 kg (0.81301% reduction); finest verified displacement was
4.535481666308513 µm against the unchanged 6 µm constraint, with GOOD numerical
confidence and criterion met. The unequal refinement ratios still produce the
honest warning that extrapolation is withheld. No warning or tolerance was
weakened to obtain acceptance. Private socket/session audit data remains ignored;
the concise local result is `final-live-summary.json`.

## Deliberately deferred and remaining limitations

- Ground-shadow changes, palette redesign, font replacement and broad BUILD
  aesthetic redesign were explicitly outside this phase.
- Named enum/reference controls cycle through valid catalog entries; searchable
  popup lists and type-ahead are future convenience work. Core validation still
  rejects incompatible engineering references.
- Historical experiments have no authoritative creation-time field. Labels use
  recorded domain/duration/sequence and source revision instead of inventing a
  timestamp or modifying frozen result metadata.
- Diff records retain bounded Previous/Next groups; fields within a group and
  the operation Timeline scroll. This avoids a new virtual-list abstraction.
- Long user-authored names still use fitted labels with tooltips in constrained
  controls. Normal representative labels have no major overlap or truncation.
- This verifies the exercised native window sizes and representative projects;
  it does not claim a full VoiceOver audit or arbitrary display/font scaling.
- Scientific uncertainty and unsupported regimes remain visible. A successful
  algebraic solve is not presented as proof of mesh convergence.

## Delivery

Implementation and documentation remain on `main` without history rewriting.
The delivery commit contains this report, ten final screenshots and the compact
validation evidence. The final commit hash and post-commit clean-tree/bundle
verification results are supplied in the completion message.
The requested full-history export is
`.local/export/laboratory-phase16-uiux-ready.bundle`.
