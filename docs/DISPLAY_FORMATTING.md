# Display formatting and measuring (Phase 24B-D)

One C library decides how a number is shown, for the interface and for the Engineering API alike. The rule that matters: **the data is never rounded, only the text is**. An API result carries the full
value, the evidence band when there is one, and a suggested display string; the interface draws that string or calls the same function.

## `lab_format_value` (`include/lab/format.h`, `src/core/format.c`)

```c
LabFormatted f;
lab_format_value(LAB_FQ_STRESS, 1.84237e8, 0.008 * 1.84237e8, &f);   // f.text "184 MPa", f.number "184", f.unit "MPa", f.significant 3
```

* **Digits follow the kind of quantity.** A length or a mass of the definition shows at most six significant digits (the kernel works to 1 nm, `LAB_LINEAR_TOL`), a frequency five, every response
  computed by a discretization four. Nothing in this product is better than four digits for a response, so a fifth would be noise presented as knowledge.
* **Digits follow the evidence band when there is one:** `digits = floor(-log10(band / |value|)) + 1`, at least one and at most the maximum of the kind. A result known to ±0.8 % shows at most three
  digits ("184 MPa", "15.3"), ±5 % two, a band as large as the value one. The last digit shown never resolves finer than the band. With a band the zeros that carry resolution stay ("3.0");
  without one the trailing zeros are stripped ("20 mm", "1.6 mm").
* **Units.** Each kind has a ladder (`nm µm mm m km`, `Pa kPa MPa GPa`, `mg g kg t`, `mN N kN MN`, `mHz Hz kHz MHz`, `K`, factors without unit, `°`, `ns µs ms s h`, `nJ … MJ`). The unit is chosen from the
  value **as it will be shown**: 999.96 µm is "1 mm", never "1000 µm". Zero is shown in the everyday unit of the kind ("0 mm", "0 MPa").
* **Limits.** Not finite → "n/a" (0 significant digits). Large and small magnitudes never switch to an exponent. The decimal separator is always `.` whatever the process locale. A decimal tie written
  by the user rounds the way it was written (293.15 K → "293.2 K": a relative nudge of 1e-14, far below any digit shown, undoes the binary representation).
* `lab_format_significant(kind, value, band)` returns the digit count alone (the API reports it, so a client can render the same number with its own widget).

**A value next to its limit** (`lab_format_against`, UI-4 v0.1). A verdict shows a value beside the limit it is judged against, and the digits of the kind can make them read the
same: the strut of the demo had buckling factors of 1.99982 and 2.000001 next to a limit of 2, and both read "2". `lab_format_against(kind, value, band, limit, &v, &l)` starts from the
digits of `lab_format_value` and adds one at a time while the shown value would read equal to the shown limit or on the other side of it (both rounded the same way), up to 17: "1.9998" and
"2.000001" against "2", "0.49995 mm" against "0.5 mm"; 1.6 against 2 stays "1.6". The limit gets at least the digits of its kind and as many as the value got, trailing zeros stripped. It is used
for the value of a verdict and the ends of its band (API `requirement.*`, task attempts, the Result chapter, the scene card and the ask lines of the text), and for a margin against 1 (a ratio)
or 0 (a difference). The core's sentences print SI numbers with `lab_format_precision_apart(value, limit, 4)`, the `%g` precision that keeps them apart ("the conservative end 2.000001 meets
the limit 2"). This is the one place where a band does not cap the digits: the extra digits say which side of the limit the number is on, not that it is known that well; the band is shown beside
it. The data is never rounded. Test: `test_format`.

**Labels of the scene** (`lab_readable_display_quantity`, `src/app/readable_scene.c`). The size of a load on its arrow, the dimensions of the sketch mode and the volume of a part's card go
through this library ("6.58 N" for a resultant of 6.579736267392906 N, "2000 N", "12.5 mm"); a unit without a kind (an acceleration, a moment, a line load, a volume) keeps the unit the text
writes and the four digits of a factor. The text pane and the editable fields of a card keep the exact quantity. Test: `test_ui_layout` (`scene_labels`).

Replaces the interface-side helpers (`lab_format_quantity` in `src/ui/design.c`, `format_length` in `src/app/model.c`): they stay until the UI phase moves to this library.

## Measuring (`lab_cad_snap`, `lab_cad_measure_distance`, `include/lab/evaluate.h`)

The reported "19.999987 mm" for a 20 mm edge was not a geometry problem. The Measure tool took the point where the ray of the pointer meets the tessellated surface, and the pointer reaches that point
through float32: `lab_camera_project` computes the clip coordinates in float and a click is a `(float)` pixel. One float step of a pixel near 600 is 6e-5 px, about 25 nm of model at the default zoom;
a real click is a whole pixel (≈0.4 mm). `tests/test_measure.c` reproduces it (a click on a 20 mm corner reads 19.997 mm). The kernel evaluates its vertices in double.

The rule, in the core so that the interface (UI-2) and the API both obey it:

1. **Snap** each picked point to the nearest kernel vertex (a profile corner at either end of a sweep) or arc centre of a visible Part within the caller's radius (a few pixels in model units). A full
   circle has no vertex (its seam is not one). Nothing within the radius is not an error: the point stays as picked.
2. **Round** the distance of two snapped points to the kernel tolerance (`lab_round_to_tolerance`, 1 nm).
3. **Authoritative value.** If the rounded length equals the evaluated value of a length parameter within a few kernel tolerances, the value of the *definition* is returned (`authoritative`, `parameter`,
   `source` "parameter w (Part Plate)"): a 20 mm edge from `w = 20 mm` is exactly 0.02 m.
4. **Uncertainty.** Both ends snapped: 0. Each unsnapped end contributes the snap radius. Pass it as the band to `lab_format_value` and the digits follow what the pointer could resolve.
