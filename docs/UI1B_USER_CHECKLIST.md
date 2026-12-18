# UI-1b — hand checklist (5–10 minutes)

Run `build/release/lab examples/nonlinear-arc-length-demo.lab` (or `LAB_WINDOW_DISPLAY=secondary` to open it on the second monitor). The 1× monitors are the point: judge the text at 100 %.

**Typography**
1. Open Model with a part selected. Read the inspector (L, W, H, units), the source list and the strip of questions. Is the text comfortable without leaning in? Is "mm" readable as two letters?
2. Settings (gear) → *Text size* → **Large**. Everything should grow together: columns, buttons, rows. Nothing may look squeezed or cut. Go back to **Standard**. Close and reopen the app: the choice is kept.
3. Appearance → Dark, then Light. Look at the grey (muted) texts and at the disabled button states: still readable? Is white on the blue button clear?

**Circuit** (open `build/controlled-arm.lab`, or start from an empty project)
4. In the source list click *Driver0*: short inspector, **Details** opens the rest. Change a value (Duty); drag the component on the schematic; wheel to zoom.
5. Empty project → *Add to the model → Circuit*: the *Component* button is highlighted and the sentence under the palette says what to do. Add a resistor: it is dashed, says "Not connected", its terminals are ringed. Add a voltage source, click a terminal then another to wire them, add a *Ground*: the warnings go away one by one and the palette stops insisting.
6. *Check DC*: voltages appear on the schematic; edit a value and they disappear.

**Code**
7. Click the controller: the program, the wiring table at the right (each pin says what it reads or drives). Click a pin row: its range appears.
8. Type a mistake (delete a closing parenthesis) without leaving the editor: a squiggle in the code, a dot in the gutter, the message after the line and the red banner above. Fix it: *30 instructions* returns. ⌘Enter validates.
9. *New joint sensor*, *Add pin ▾*: new rows appear in the source list.

If anything is hard to read or feels wrong, say which screen and which size.
