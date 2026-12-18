# UI-3 checklist for the owner: delegate a task and understand what is proposed (about 10 minutes)

For the automation behind it see [UI3_REPORT.md](UI3_REPORT.md). Everything below is done by hand, in the real window, on copies (nothing under `examples/` or `tests/` is touched):

```sh
rm -rf build/ui3-demo.lab build/ui3-strip.lab
cp -R examples/nonlinear-arc-length-demo.lab build/ui3-demo.lab      # the Box, with two tasks that the project already holds
cp -R tests/fixtures/task/strip.lab build/ui3-strip.lab              # a beam: a task takes a few seconds on it
build/release/lab build/ui3-demo.lab
```

## 1. What was delegated, from the data the project holds (2 min)
1. **Assistant**. On the left, **TASKS**: two cards, each with a state in words and a shape. The one that waits for you comes first: **Proposal ready**. Nothing was run: this is the journal the project saved.
2. The card on the right says, in this order: **what changes** (*tw, tf 1.4 mm → 1.44 mm*), then each requirement with the core's verdict (**MEETS**), its value before and after, its margin, how far to trust it (**CONVERGED** and the core's sentence) and what is verified and what is not. Two verdicts of one scope say it once and "as above".
3. Under them: the mass before and after, the decision (**Reject · Compare · Accept**) and the core's own summary, which you can read whole. Nothing here is a sentence of the interface about the outcome.
4. Scroll: **What you asked** (the same words you would have clicked) and **What it tried**, one row per attempt with the core's reason; click a row to see its requirements.
5. The other task says **Not determinable**. Its card shows the core's text whole: the engine could not judge a requirement, and *this is NOT evidence that no solution exists*. Below it, what it could not judge, with **See its answer** and **Open its question**, and **Widen the range** / **Run again as a copy**. Nothing is green on this page.

## 2. Delegate a task and watch (3 min)
1. Quit, then open the strip: `build/release/lab build/ui3-strip.lab`. **Assistant** opens on the sentence.
2. Click the dashed **what changes** and pick **t**. **the requirements**: both. **larger or smaller?** → **larger** (a thicker strip is safer: this is yours to say, the engine never guesses it; **Delegate** stays grey until you do). The range (1.6 to 2.6 mm) and the step (20 µm) are suggested from the current thickness: edit them, the step is the precision you ask for. Try a step that does not divide the range: the core says why it refuses.
3. **Delegate**. The task appears in the column, **Working**. The right side says what it is trying now, and the attempts appear as they are recorded, each with the reason of the core. The window stays usable (try the text size, a menu, **Cancel** once and run again with *Run again as a copy*).
4. **Proposal ready**: *t 2 mm → 2.52 mm*. **Compare** opens **Result** in Compare on the proposed variant; the variant has no result of its own yet, and says who proposed it (**Solve this variant** is there). Go back to **Assistant**.
5. **Accept**. A band says the proposal was applied, with **Undo**; the card says **APPLIED**, when, and by which engine; **HISTORY** in the column keeps it. **Undo** (⌘Z): the card says *Applied, later undone* and that it is not in the model any more; ⇧⌘Z applies it again.
6. The project says **Unsaved**: a run is content. Close the window (the red button): it asks. **Keep working**. **Save and close** keeps the run in the project.

## 3. An agent works (3 min)
1. **+ New task**. In the column, under **RUNS ON**, choose **An external agent**; say the same sentence; **Delegate**. The card says **Waiting for an agent to take it over** and gives the path of the local API (**Copy the API path**).
2. In a terminal, start the scripted agent, which has no language model, with that path (the 1.0 slows it so that you can watch):
   ```sh
   python3 tests/fixtures/agent/task_agent.py "<the path>" 1.0
   ```
3. The task says **An agent is working**; the card says *scripted-bisection-agent 1.0 — declared by the client, not verified*; **AGENT ACTIVITY** lists its session; the attempts appear as it records them. It ends with a proposal that has the same card as the engine's.
4. Click the session. **WHAT IT WOULD CHANGE** says, in words, *Parameter t: 2.52 mm → 3.82 mm* (its own draft), **What it did** counts what it did, **Evidence it gathered** lists its solves. The draft was made on an older model: it can only be rejected. **Reject**.
5. **Accept** its proposal: the history attributes it to the identity it declared, not verified.

## 4. Where the providers went (1 min)
Settings (the gear) → **Assistant settings (advanced)**. The provider session (a program on this Mac, OpenAI, Anthropic) is here, not on the first screen, with **what leaves this Mac** for each choice; **Run** with a hosted model and no key starts nothing and says so. **Who runs a task** and **Connect an agent** are below.

## 5. Also try (1 min)
* **Text size: Large**, Light and Dark, the window at its smallest: nothing is cut, nothing overlaps.
* ⌘K, type "ask": **Ask the Assistant** opens the sentence.

What to report: any sentence about the outcome that you cannot find in the core's summary, the reasons of the attempts or the verdicts; anything green that is not a verdict met; a state you do not understand at a glance; anything that stutters while a task runs.
