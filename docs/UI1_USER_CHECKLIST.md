# UI-1 — ten minutes by hand

What only hands can judge: the feel of the new structure and of the Model chapter. Everything measurable (layout invariants at five window sizes, three appearances, scales 1 and 2; native acceptance in
Dark, Light and System) is already checked by tests; see [UI1_REPORT.md](UI1_REPORT.md). Build and open the demo:

```sh
make -j4 build/release/lab && build/release/lab examples/nonlinear-arc-length-demo.lab
```

Use the physical mouse or trackpad. If something is wrong, note the step number.

## 1. The frame (2 min)
1. The top bar shows the project name with **Saved**, four chapters **Model · Study · Result · Assistant** in the middle, and on the right **⌘K Find or ask…**, undo, redo and a gear.
2. Click **Study**, **Result**, **Assistant**, **Model**: the surface changes, the bar does not move, the selected chapter is the lifted one. (Study, Result and Assistant still show the existing screens
   inside the new frame; they are redesigned in the next phases.)
3. Click the **gear**: a popover opens under it with Appearance, Perspective/Orthographic, Display, Quality. Click **Dark**: the whole window changes. Click on the *title area* of the popover (not on a
   control): nothing happens behind it. Press **Esc**: it closes. Open it again and click anywhere outside: it closes and the click does nothing else.
4. Click the **project name**: Save, Open project…, Reload, Export STL. Close it with Esc.

## 2. Find or ask (1 min)
1. Press **⌘K** (or click the field). Type `strip`: objects, studies and commands that match appear; the first row is selected.
2. **↓ ↓ Enter** opens the second row. Press **⌘K** again, type `dark`, Enter: the appearance changes. Esc closes the palette at the first press.
3. Type something that matches nothing: the last row says **Ask the Assistant** and says that nothing is sent. No AI is needed for any of this.

## 3. The Model chapter at rest (2 min)
1. With nothing selected the right side says **Needs attention** (nothing, in the demo) and lists the nine studies with their state: **Not solved**. Nothing claims a verdict that does not exist yet.
2. Under the model the strip **Questions about this model** shows the first studies as cards with a state word. **N more ▾** opens a list grouped by state. Make the window narrower: fewer cards, the
   rest goes into that list. There is one accent button on the screen: **Ask a question**.
3. In the list on the left click **Box 139.104 g**: the part opens (two features), the right side shows its dimensions with their values, the material (honestly: *No material set*), the volume, the
   position. The model gets **three dimensions** drawn on it. Click **Details**: expressions, parameters, the features in order.

## 4. Build a part from nothing (3 min)
Open a new empty project (any empty project path, or `build/release/lab` with no argument).
1. The model is empty; the only accent button is **New part**. Click it. Now the palette at the bottom highlights **Sketch**.
2. Click **Sketch**, click two points in the model: a rectangle with its **width and height** drawn on it. The palette in this mode has the sketch tools, **Delete**, **Cancel** and one accent
   button, **Finish**. The line under the palette says what the next click does.
3. Click **Finish**: the palette now highlights **Extrude**. Click it: a solid, with its three dimensions. The right side shows **Distance** and *One direction / Symmetric*.
4. Type `10 mm` in Distance and press Enter: the solid grows. **Measure**, click two points: the distance appears as a label with the digits the measurement supports (`20 mm`, not `19.999987`).
5. **⌘Z** undoes, **⌘⇧Z** redoes. Click **Pattern ▾**: Linear, Radial, Mirror.

## 5. Circuit and code (1 min)
Open `examples/controlled-arm.labscript` through `labctl` first if you do not have a circuit project, or any project with devices. In the left list click a device under **CIRCUIT**: the existing
circuit editor opens inside the new frame and the top bar shows **‹ Shape · Circuit**: click it to come back.

## Report
Anything that felt slow, unclear, or that you could not find without being told: write the step number and one sentence. That is the evidence the next phase starts from.
