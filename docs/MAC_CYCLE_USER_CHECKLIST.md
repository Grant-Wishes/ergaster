# Mac cycle 23 — what to check by hand (10 to 15 minutes)

You need the Mac mini with the repository at the commit of the cycle, a terminal in the repository folder, and no other Ergaster window open.
Everything below is done on a **copy** of the demo project: opening a project takes a lock file beside it, and the scenario commits a change in memory.

```sh
make -j8 all                                       # about 10 s on a warm tree; flags are -Werror, no warning is expected
cp -R examples/nonlinear-arc-length-demo.lab "$HOME/Desktop/arc-demo.lab"
build/release/lab "$HOME/Desktop/arc-demo.lab"     # or: make app && open build/Ergaster.app --args "$HOME/Desktop/arc-demo.lab"
```

The window opens in BUILD with two parts, a thin **Strip** (1 m) and a **Box 139.104 g** (250 mm). Dark, Light and System themes are chosen with the button at the top right.
Projects saved by the Phase 15 application do not open any more (forward-only formats, no migration): this is expected.

## 1. Open the demo and solve (about 3 minutes)

1. **Simulate**, then **Structural**. The left list shows nine studies. Click **Strip perfect, arc length, both secondary branches**.
2. Press **Solve FEM**. About a quarter of a second later the status bar says "Nonlinear load path converged". Expected: nothing in red, no dialog.
3. Click **Strip imperfect (lateral tip force 0.1 %)** and **Solve FEM**; then **Strip perfect, arc length, fundamental path only** and **Solve FEM**.
4. Optional, 12 s: **Box 139.104 g axial compression (control case), arc length**, **Solve FEM** (the window stops redrawing while the solver works: this is the CPU solve on the main thread, not a hang).

## 2. Look at the curves in ANALYZE (about 5 minutes)

Click **Analyze**. The left list holds the results you solved. Click the first (the perfect strip). The central area is now the **Equilibrium path** chart:

| What to see | Expected |
|---|---|
| green banner | `COMPLETE — LAMBDA_TARGET`, "1 critical point. 2 UNSTABLE increments." (green means a REQUESTED stop was reached; the unstable stretch is declared in the text) |
| lines | solid green: STABLE; dashed red: UNSTABLE. The straight fundamental path is green up to the load factor 1 and **dashed red above it**; two green curves leave the bifurcation to the right (the post-buckling branches `+mode` and `−mode`, mirror images: they coincide because the abscissa is the largest displacement, which has no sign) |
| marker | a diamond with the number 1: **simple_bifurcation**, λ_c = 1.0051686 (the discrete strip buckles 0.5 % above the Euler load) |
| click the marker, or the button `#1 simple_bifurcation` | the lines under it: type, bracket of λ, the three tests (ρ about 1e-20, no sign change of dλ/ds, negative eigenvalues 0 → 1, "the three tests AGREE"), the eigenvalues, "critical mode stored" |
| chips `All`, `Fundamental`, `+mode`, `−mode` | the chosen branch stays in full colour, the others are dimmed |
| button `x: Largest displacement m` | cycles to `x: Arc length s` and back |
| `Other views` / `Equilibrium path` | the older plots (reaction, plastic strain, Newton iterations...) and back to the chart |

Now the other results:

* **Strip imperfect**: green banner, **no marker**, a smooth green line through the knee up to λ = 1.3, one branch.
* **Box axial** (if solved): two squares **#1 and #2 multiple_bifurcation**, λ about **29.77** and **30.97**, "near-degenerate YES (cluster)"; no branch is followed. The line is green up to the first marker and dashed red after it.
* **A partial path, on purpose** (30 seconds): SIMULATE → Structural → study *Strip perfect, arc length, both secondary branches* → scroll the left list with the mouse wheel to the bottom, switch **Advanced** on, scroll again and open **Nonlinear**; in the Inspector set **Increments** to **5**, then **Solve FEM**, **Analyze**. Expected: a **red banner `PARTIAL path — the capacity of attempted increments was reached`**, a crossed circle at the last point, never green. Undo with the toolbar arrow (or Cmd+Z) afterwards.
* **Load control stopped at an inertia change**: the same strip under `structural.path` (load 1.3) gives an **orange banner `STOPPED at a critical point — the path is NOT complete`**, a bar marker with the load-factor bracket [1.0047, 1.0053] and no point beyond it. (The test suite does this; by hand it needs a `structural.path` record, which is optional here.)
* Switch Dark → Light → System with the button at the top right: the chart, its colours and its text follow the theme, nothing overlaps.

## 3. Run the agent scenario and watch it in the window (about 5 minutes)

Close the window. In the terminal:

```sh
mkdir -p tmp/hand && cp -R examples/nonlinear-arc-length-demo.lab tmp/hand/demo.lab
LAB_AGENT_SOCKET="$PWD/tmp/hand/lab.sock" LAB_PROFILE_WORKSPACE=5 build/release/lab tmp/hand/demo.lab &
```

The window opens in **Agent**. In a second terminal (use `--size-mm 12 --no-evidence` for a 30-second run; without them the run is the real one, 5 mm mesh, about two minutes):

```sh
python3 tools/agent_scenario_box.py --socket "$PWD/tmp/hand/lab.sock" --size-mm 12 --no-evidence --pause 4
```

The script prints one line per step; during the four-second pauses look at the window:

| Step printed | In the window |
|---|---|
| `inspect` | nothing changes; the status bar says **Saved** |
| `draft` (1.0 mm) | the session list gains **2 external / Ready**, the review pane **follows it**: *Draft available for review*, the structured diff (`tw` 1.4 mm → 1 mm, `tf` 1.4 mm → 1 mm, and the two mesh sizes), **Apply** and **Reject** enabled, "The live project is unchanged by this draft" |
| `decide  DISCARD 1 mm` | the session becomes **Rejected**, Apply/Reject greyed, the live revision is the same as before, status bar **Saved** |
| `draft` (1.6 mm) | a new session, a new diff |
| `decide  COMMIT 1.6 mm` | the session becomes **Applied**, the live revision grows, the status bar turns to **Unsaved changes** |
| `undo/redo` | the live revision grows twice more (undo, redo); the final state is the 1.6 mm wall. Press the **undo arrow** of the toolbar once yourself: the wall goes back to 1.4 mm, and the redo arrow restores it |

The last line must be `AS DESIGNED ['DISCARD', 'COMMIT']`. With the real 5 mm mesh the numbers are:

| | linear factor | first critical load | mass | decision |
|---|---:|---:|---:|---|
| baseline 1.4 mm | 29.493 | 29.773 (cluster) | 139.10 g | — |
| 1.0 mm | 10.776 (0.365 ×) | 10.861 | 100.44 g (−27.8 %) | DISCARD |
| 1.6 mm | 43.343 (1.470 ×) | 43.676 (1.467 ×) | 158.11 g (+13.7 %) | COMMIT |

Finish: quit the application (Cmd+Q, do **not** save), `rm -rf tmp/hand "$HOME/Desktop/arc-demo.lab"`.

## If something is different

Write down the step and what you saw. The three things that would be real defects: a green banner on a path that did not complete; an unstable stretch drawn solid green; a draft or a commit of the agent that the window does not show after a few seconds.
