# Phase UI-1b — typography and legibility, then Circuit and Code in the new design

Mac mini (Apple M4, macOS 27, Metal), repository at `6e107f3` (the 24A and the rebased UI-1). Scope: why the text was hard to read and its correction (Parts A–C), then the migration of the Circuit and Code
sections of the Model chapter onto the layout engine (Part D). The numerical core and the Engineering API were not touched. Hand checklist: [UI1B_USER_CHECKLIST.md](UI1B_USER_CHECKLIST.md).
Images: `tmp/ui1b/specimen.png`, `tmp/ui1b/typography_before_after.png`, `tmp/ui1b/circuit_code_before_after.png`.

## 1. Diagnosis (Part A)

**A1. The display.** Two external monitors, both 1920 × 1080 at scale 1× (`system_profiler`: S22F350, the main display, and S24D330). The owner works on the first; scripted runs of the application now open on the second
(`LAB_WINDOW_DISPLAY=secondary`, default of `tools/ui_shots.py` and `tools/run_native_macos.py`). Everything below is therefore a 1× problem: no Retina smoothing to hide a weak rasteriser.

**A2. Inventory** (37 states, 1 779 texts drawn, Light and Dark; `tmp/ui1b/diag/`).

| Requested size (pt) | texts | | Drawn size | |
|---|---|---|---|---|
| 11 · 12 | 2 · 42 | | the draw function floors every size at 13 | no text under 13 |
| 13 · 14 · 14.3 | 445 · 505 · 7 | | | |
| 15 · 16 · 16.5 · 17 · 20 | 47 · 710 · 4 · 11 · 6 | | | |

So 97 % of the text was already 13 pt or more **on paper**. Contrast (WCAG ratio of the tokens): text ≥ 8.3; muted 4.35 (Dark, on the selected row) to 7.7; **failures**: Dark muted on selection 4.35; white on the primary
button 3.96 (rest) and 3.30 (hover); disabled text 2.65–3.24 in Light and 2.79–4.22 in Dark (3.08 on raised); Light warning on selection 4.40; border of fields 2.53 (Dark, raised) and 2.81 (Light).

**A3. The rendering pipeline** (`src/render/font.c`, `render.c`, `native.c` as they were):
* every glyph was rasterised **once** into a 2048 × 1024 atlas by `stbtt_PackFontRanges(font_size=32)`; and stb's `font_size` is a **line height** (ascent − descent), not an em. Inter has a line height of 1.210 em and
  Roboto Mono of 1.319 em (read from `hhea`), so the atlas held Inter at 26.4 px and Roboto Mono at 24.2 px. A token of 14 was drawn by scaling that bitmap by 14/32: **an em of 11.6 px for Inter, 10.6 for the mono
  face**; the "13-point floor" was a 10.7-pixel em. The measured widths (advance × size/32) had the same error, so layout agreed with the drawing and nothing looked wrong in the tests;
* the bitmap was **minified** 1.6 × to 2.5 × with a bilinear sampler and no mipmaps, at positions that were not on the pixel grid (the pen advanced by fractions, the baseline sat at any height);
* no treatment of the framebuffer's gamma (light text on dark looked thinner than dark text on light of the same weight); semibold was the same glyphs drawn twice, a third of a point apart;
* nothing placed a stem on a pixel column: at 1× a 1.2-pixel stem lands on two columns at half coverage.

**A4. Weights of the factors**, with the evidence of `tmp/ui1b/diag`, `tmp/ui1b/ba`, `tmp/ui1b/specimen.png`:

| Factor | Weight | Evidence |
|---|---|---|
| **Effective size** (em 83 % / 76 % of the declared size) | **dominant** | the same token measures 21 % taller after the fix (Inter) and 32 % (mono); this is what "11 px" was |
| **Rendering** (minification, fractional placement) | **large** | ink density of the text boxes 0.095 → 0.129 (+36 %); pairs of glyphs such as "mm" no longer merge; the same letter now has the same shape everywhere |
| Weight and gamma | medium | muted and regular was the palest, thinnest combination; light-on-dark lifted |
| Contrast | **small**, but real for the five failures above | 4.5 : 1 holds almost everywhere already |
| Sharpness of the stems | small gain | fraction of anti-aliased pixels among the ink 0.541 → 0.518, of fully covered 0.226 → 0.245: without hinting an outline cannot put its stems on whole pixels; light vertical hinting helps the horizontals only |

## 2. Corrections (Part B)

* **B1 Rendering.** `src/render/font.c` was rewritten: glyphs are rasterised on demand **at the exact device size** (`px = size × display scale`), into a growing shelf atlas (2048 × 2048, emptied between frames if
  ever full; the platform makes the texture again when `lab_font_revision` changes). Baseline on a pixel row; pen on a pixel column below 18 device pixels and a quarter of a pixel above; x-height brought to a whole
  number of pixels (light vertical hinting); coverage through a curve per polarity (light on dark `^0.72`, dark on light `^0.90`); quads whole device pixels with texel-exact coordinates. Characters missing from a face
  come from the other. `test_design` checks at scale 1 and 2 that every vertex of a text is on a device pixel and every texture coordinate on a texel.
* **B2 Scale and metrics** (tokens in `design.h`/`design.c`). Display 30, title 20, headline 16, body 14, caption 13 (floor), mono 14; lead 1.35; Inter's dynamic metrics for the tracking; medium weight for buttons,
  chips, pills, status words, values and **every muted text**; semibold for headings and the selected segment. The weights are synthesised from the default instance of the variable fonts (stem widening by 1.1 % / 2.4 % of
  the em, with the matching advance), not by drawing twice. Roboto Mono: same optical size as the body (x-height 52.8 % against 54.6 %).
* **B3 Contrast.** Dark: muted `a7b3c4`, disabled `8691a1`, border `747e8d`, primary `336ba3` / hover `3977b0` / pressed `2d5f90`. Light: disabled `778290`, warning `8c5c1a`, accent and info `236ba3`, border `7a899b`. `test_design`
  (`contrast_tokens`) checks every foreground on every background it is drawn on at 4.5 : 1, disabled text and control borders at 3 : 1, in both themes.
* **B4 Boxes.** The strip of questions, the columns of the shell (they grow with the text size), the field text (it used a legacy 16-point token and a hard-coded 14), the line numbers and the code view all come from
  tokens now; "Add to the model" fits its button. The hosted surfaces were not touched (they keep their coordinates; `test_ui_hosted` says none got worse).
* **B5 Text size.** Settings → *Text size* (Standard / Large; also in Find or ask), persisted in `text_size.txt`. Large: 34 / 24 / 18 / 16 / 15 / 16, controls 32 / 36 / 44, rows and pills 28, toolbar 48.
  `test_ui_layout` has the text size as a fifth axis of its matrix.

## 3. The owner's choice (Part C)

`tmp/ui1b/specimen.png` (windows of the real application, one process per column): **A** the tree before the phase, **B** Inter with the corrections, **C** IBM Plex Sans with the same corrections (OFL, humanist
details and open apertures, chosen against Source Sans 3 because its x-height is larger and both are variable files), **B+** Inter in Large. The owner chose **B, Inter, with Standard as the default size**. The
alternative was not kept in the tree (no asset, no licence, no code path); the comparison tool (`tools/ui_specimen.py`, `src/app/specimen.c`, `LAB_UX_SPECIMEN=<heading>`) stays.
`tmp/ui1b/typography_before_after.png`: the model screen before and after, Light and Dark.

## 4. Circuit and Code in the new design (Part D)

Both sections are now declared with the layout engine inside the Model chapter: the same source list as Shape (devices and nets, controllers with their pins, sensors; selection highlighted), the strip of questions
below, and the same breadcrumb-free navigation (a part in the list leads back to Shape). `src/app/circuit.c` (the schematic and its pointer handling, kept from the hosted editor, plus the new UI) and `src/app/code.c`
replace `electrical_editor.c`.

**Circuit.** The schematic is drawn *under* the tree, like the 3D scene of Shape, and moved with the pointer as before (drag, wheel zoom, pan, click two terminals to wire). A short inspector per selection with
**Details** for the rest. The floating palette (*Component ▾ · Net · Ground · Delete*) highlights **the natural next step** (components, then a source, then wires, then a ground) with a sentence under it, and the
schematic shows the state itself: an open component is dashed with a "Not connected" pill and open terminals are ringed, a net with one terminal says "Floating", "No source" and "No ground" are said once at the top.
*Check DC* draws the operating point on the schematic (voltages at the terminals, V and A under the components) until the circuit is edited; running the circuit over time is the question of Study, one click away in the strip.

**Code.** The program in the middle with line numbers (tokens), the compiler's diagnostic drawn **in the code** (a squiggle under the byte it points at, a dot in the gutter, the message after the line) and said once in a banner
above the editor, with the live state "N instructions" / "Does not compile"; the inspector answers "how is this wired": the tick period and one row per pin saying what it reads or drives (`← Encoder0`, `→ …`,
"not connected"), the selected pin's range, frequency or bits, the part in Details with the programming interface. Sensors have their own short inspector.

**D3. Capabilities, before → after.**

| Hosted WIRE / CODE | Now |
|---|---|
| device palette (11 types) + *Add device* | *Component ▾* menu in the palette; the new component is selected and the schematic refits |
| *New net*, *Ground*, *Delete selected* | palette *Net*, *Ground*, *Delete*; the delete icon of the inspector |
| list of devices and nets | the source list (shared), with selection |
| schematic: select, drag (persisted as a symbol), wheel zoom, pan, terminal wiring, ground symbols, live values | same code, same behaviour; now inside the centre, under the floating palette |
| *Fit layout* (and fit on opening) | *Fit* in the view pill, and after adding a component |
| *DC solve* (a status line) | *Check DC*: the status line **and** the values drawn on the schematic |
| *Open in Study* | the strip's *Ask a question* (primary when the palette has nothing to recommend) |
| device inspector: name, up to 12 parameters (units, choices), waveform and 6 wave parameters, entity / joint / control ids, a net per terminal, live V/I/W/SOC | key values first, **Details**: name, the other parameters, links (part, joint, control), terminals, waveform parameters; live values in a section; references are chips that step through the candidates, as the old picker did |
| net inspector: name, ground toggle, live voltage | name, *Reference ground* chip, DC and live voltage, the terminals it connects (click selects the device) |
| *Settings* (solver method, steps, tolerances, coupling interval, Newton limit) | Details of the circuit overview (nothing selected) |
| controllers: list, *New controller*, source editor, 767-byte limit, *Validate program*, live compile feedback | source list; *New controller*; the same editor (now with line numbers, diagnostics in place); *Validate*; limit message kept; the banner |
| tick period, entity, API reference | tick period; part and **Programming interface** in Details |
| pins: type tool + *Add pin*, list, source / low / high / PWM frequency / ADC bits, live out and ADC | *Add pin ▾* menu; pins listed in the source list and in the Wiring table; pin inspector; live values |
| *New joint sensor*, sensor list, type, joint, entity, scale, offset, counts per turn | *New joint sensor*; sensors in the source list; their inspector |

Nothing was dropped. Beyond the old behaviour: *with the Measure tool a click measures even under a dimension label*; the viewport of the Model chapter is now the workspace **without** the strip (the acceptance and the
pointer used the larger rectangle).

## 5. Numbers

| | |
|---|---|
| `test_ui_layout` (hard gate) | **33 migrated surfaces (14 new: Circuit and Code; the toolbar-over-Circuit entry became real surfaces), 1 925 audited states** (5 window sizes × 3 appearances × 2 scales × **2 text sizes**), 302 295 nodes, 114 150 texts, 6 178 assertions, zero violations; the gate still fails on a deliberately broken tree |
| `test_design` | 1 775 assertions (type scale, contrast of the tokens in both themes, text on the pixel grid at scale 1 and 2, font fallback) |
| `test_layout` / `test_annotate` | 168 / 44 assertions |
| `test_ui_hosted` | 55 states (the 20 wire / code states moved to the hard gate), none worse than the baseline |
| Native acceptance | foundation 31, shell 29, CAD 50, mechanics 58, electrical **110** (the Circuit and Code steps now drive the new controls), agent, thermal 22, structural, fluid: all pass |
| Sanitizers | the five UI suites clean under ASan + UBSan |

## 6. Limits

* Not validated on a 2× display (none available); the rasteriser takes the scale from the platform and the tests run scale 2.
* No bytecode hinting: stems are not snapped to whole pixels (A4); weights are synthesised, there are no static Medium and SemiBold faces.
* The thermal and fluid networks, Study, Result and the Assistant are still hosted: they keep their sizes and do not follow the text size setting; they are the next migrations.
* gcc `-Werror` and CUDA do not exist on this Mac; they ran on the DGX. The synchronisation with the DGX **happened**: HEAD `374b01b` on both trees, `make verify-fast` green on both (Mac 1 105 s; DGX 154 steps, 1 196 s, gcc `-Werror` and the CUDA build included). The two gcc `-Wmisleading-indentation` findings of that run are the commits `d8a75fd` and `374b01b`.
* The setting says "Text size: Standard / Large" like the rest of the interface, in English.

## 7. Roles and commits
`opus-architect` and `haiku-worker` were not used: the steps were shorter to do and verify directly (the font pipeline and the engine integration had no open architectural question). Commits: see `tmp/ui1b/SUMMARY.md`.
