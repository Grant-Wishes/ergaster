# UI-2 checklist for the owner: ask a question, read the verdict, compare, decide (about 10 minutes)

For the automation behind it see [UI2_REPORT.md](UI2_REPORT.md). Everything below is done by hand, in the real window. Use the demo with coarser ladders so that the solves take about a minute and a half each:

```sh
python3 tools/make_fast_demo.py        # writes build/ui2-demo.lab: the same demo, buckling ladders of three levels (9, 4.5 and 2.25 mm)
build/release/lab build/ui2-demo.lab
```

(The real demo, `examples/nonlinear-arc-length-demo.lab`, runs the real ladder down to 1.25 mm: about seven minutes for each definition on the Mac. Same physics, same verdicts, a different third digit.)

## 1. The home (1 min)
1. In **Model**, click an empty place of the list (nothing selected). The right pane says **Needs attention**: the counts (FAILS, UNDETERMINED, NOT_EVALUATED, MEETS) are the core's. Right now only the mass requirement is judged (it needs no solve): **MEETS**; the others are NOT_EVALUATED, and it says so.
2. The strip of questions at the bottom shows each question with its state in a word and a shape. Nothing is green but a verdict that is met.

## 2. Ask, and see what is missing (2 min)
1. **Study**. Under the toolbar: the chips of the questions (the ones that need attention first), **N more** for the rest (a menu grouped by part), **+ Ask a question**, **Other analyses** (mechanics, thermal, fluids keep their editors).
2. **+ Ask a question** → *When does it buckle?* on a part. A question is made: material, support and load are in place; the **limit** (a buckling factor of at least 3) too. Undo (⌘Z) takes the whole question back.
3. On a question that has no support or load (create one, then delete its support in the console, or ask a question about a part with no material) the model shows the missing thing as a dashed arrow with the label **Load — click here**; click it and the load appears. The path bar (Material → Support → Load → Run) has one button: the next step.
4. Open the rows of the inspector one by one: Material, Support, Load (force and direction), Limit, Mesh. **Details** has the solver, the tolerances and the convergence study.

## 3. Run in the background (2 min)
1. Pick **Box 139.104 g lateral tip load, linear buckling** (under *N more*) and press **Run**. The path bar turns into the progress: *Field solve*, then *Convergence study · level k of n*.
2. Keep working: switch to Model, open a menu, change the text size. The window does not stutter. Edit a dimension of the Box (a parameter) while the ladder runs: the inspector warns that the model changed and that the result will not apply to it; undo the edit and the warning goes.
3. Press **Cancel** once. Nothing is published: the question says *Cancelled — nothing was published*, and its verdict stays NOT_EVALUATED. Run again to the end; **Result** opens by itself.

## 4. Read the answer (2 min)
1. The big sentence is the core's title: what was computed, with the scope in brackets. Under it the verdict (**FAILS**), the margin and its band, and the bar: the black tick is the limit, the square the value, the line its band.
2. **Trust** is a label (CONVERGED) and the core's sentence about why it is not VERIFIED.
3. **Verified** and **Not verified** are right there. Where the verdict is not met the full text is open; on a MEETS it is folded to two lines (*show every item*).
4. The tiles: the critical load, the mass. **Evidence** shows the levels of the convergence study; **Details** the solver and the warnings.
5. The model on the right shows the buckling mode (shape only, the amplitude is arbitrary). **Mode ▾** steps through the modes.

## 5. Compare and decide (2 min)
1. Top right: **Baseline | Box 1.6 mm walls | Compare**. Pick the variant: *NOT_EVALUATED, no result of its own yet*; **Solve this variant**; at the end **MEETS** with a margin above 1.
2. **Compare**: two columns, the verdict, margin, trust, mass and the parameters that changed for each.
3. At the bottom: **Keep the baseline** / **Use variant Box 1.6 mm walls**. Choose the variant. The baseline is now the 1.6 mm box (the old one is kept as the variant *Baseline r…*), the results of the variant are the results of the new baseline: nothing is solved again. **Undo the promotion** (or ⌘Z) puts everything back.
4. **All requirements** (first chip of Result) shows every requirement of the project with its verdict, from every result the window has kept.

## 6. Also try (1 min)
* Settings → *Text size: Large*, and Light/Dark: nothing is cut, nothing overlaps.
* On a **nonlinear path** question (a Strip of the demo), after *Run*, the **Path** tab is the equilibrium-path chart; a path that stopped at a critical point or was only partly followed says so in amber.
* In **Model**, select the Box and measure an edge with *Measure*: a 20 mm edge reads 20 mm, not 19.999987 mm.

What to report: anything that stutters, anything cut or covered, any word of the interface that tells you the model "holds" or is "safe" (there must be none: only the core's words), anything green that is not a verdict met.
