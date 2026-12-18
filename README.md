# Ergaster

Ergaster is a desktop engineering prototype for building parametric parts and testing how they behave under load.
Edit a model as text beside its 3D view, run a study, and see whether the result meets a limit you set.

![Ergaster showing a steel L-bracket under a 120 N load, its model text, displacement field and two checks](docs/images/ergaster-bracket.png)

*The bracket from the tour below, with deformation magnified 15×. This image was rendered in software from the editor’s drawing commands.*

## v0.1 · Early prototype

Ergaster takes its name from *Homo ergaster*, “the worker”, a reference to making and using tools.
We’re sharing this preview for feedback. [Tell us](https://github.com/Grant-Wishes/ergaster/issues)
which model you tried, where the editor got in your way, or which result you found hard to judge.

- **What you can try today.** The [two-pane editor](docs/READABLE_MODEL.md) connects sketches, dimensions,
  loads and design questions to the same project. You can edit it yourself or review changes proposed by an agent.
  The C17 engines cover [structural analysis](docs/STRUCTURAL_FEM.md), [heat transfer](docs/THERMAL_FEM.md),
  [fluid flow](docs/CFD.md), [circuits](docs/ELECTRONICS.md) and [mechanics](docs/MECHANICS.md).
  Regression tests check the solvers against analytical solutions and published benchmarks.
- **Where to expect rough edges.** The green Run button starts structural studies. Other workflows may
  require the advanced views, scripts or API. Fluid grids approximate curved walls with steps, and contact
  is limited to a rigid plane. The [project format](docs/COMPATIBILITY_POLICY.md) can still change.
  Keep copies of projects you care about and independently check any design decisions.

## Build and run

Start in the repository root with Python 3, Make and a C17 compiler. The default build uses CPU solvers.

- **macOS 12+ on Apple Silicon** — install Apple’s Command Line Tools with `xcode-select --install` if needed.
  For a local app bundle, run `make app` and open `build/Ergaster.app`. See [macOS setup](docs/MACOS.md).
- **Linux** — use an X11 session with OpenGL 3.3. On Ubuntu, install the build dependencies with
  `sudo apt install build-essential python3 libx11-dev libxi-dev libxcursor-dev libgl-dev libglx-dev`.
  See [dependencies](docs/DEPENDENCIES.md) for the platform libraries.

On either platform, build and launch from the checkout with

```sh
make -j2 all
python3 tools/run_lab.py
```

The launcher keeps local state under `.local/`. For a terminal-only check, run `build/release/labctl system-info`.
The [v0.1 naming note](docs/COMPATIBILITY_POLICY.md#ergaster-v01-naming) explains the existing command and file names.

## Five-minute tour · How far does the bracket bend?

1. Start with an empty project. Paste the model below into the **model** pane and pause until the bracket appears.
   The left face is fixed. A downward force acts on the free end.

<details>
<summary>Copy the steel bracket model</summary>

```text
# the part
part "L bracket"
  thickness = 8 mm
  sketch "L profile" on XY: polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)
  extrude "Body" from "L profile" by thickness
material "steel": density 7800 kg/m³, E 200 GPa, ν 0.3
  expansion 0.000012 1/K
  reference_temperature 20 °C
  provenance "handbook values"
# how it is held and loaded
static study "Does it hold": T10, mesh 5 mm
  region "L bracket" in "steel" at 20 °C
  fixed left face of "L bracket"
    tolerance 0.001 mm
  force 120 N down at side 2 of "Body"
    tolerance 0.001 mm
  convergence "mesh check": mesh 16 mm, 3 levels, ratio 2, metric 0
    duration 1 s
    absolute_tolerance 1e-9
    relative_tolerance 0.03
# what we want to know
ask "how much does it bend?": displacement ≤ 0.5 mm of "L bracket" from "Does it hold" with evidence "mesh check"
ask "light enough?": mass ≤ 1 kg of "L bracket"
```

</details>

2. Click **▶ Run structural studies**. Read the two answers beside the `ask` lines.
   At **120 N**, the maximum nodal displacement is about **0.436 mm**, within the **0.5 mm** limit.
   The mass is about **87 g**. Select **deformation** to see where the part moves.
3. Change `120 N` to `150 N`, pause, and run again. Displacement rises to about **0.545 mm** and
   the check fails. The mass stays the same.
4. Look at the [mesh check](docs/READABLE_MODEL.md#two-layers-of-language). The verdict uses the maximum
   over nodes on the final verification mesh. The colour map shows element averages on a separate mesh.
   This example checks displacement and mass. It leaves questions about strength open.

## Work with an agent

The local [Engineering API v2](docs/AGENT_API.md) and [MCP bridge](docs/MCP.md) let an agent inspect the
model, edit a draft and propose a solution. In the window’s default **Ask before applying** mode, review
`draft.diff` and leave the draft for the person to **Accept** or **Reject**. External `draft.commit` and
`project.save` return `PERMISSION_DENIED` immediately. The draft stays available for review. Avoid retrying
the commit. The person saves separately. **Apply automatically** lets eligible edits take effect without
that approval. See the [agent quickstart](docs/AGENTS_QUICKSTART.md) for setup and [tasks](docs/TASKS.md)
for delegated proposals.

## Verification and benchmarks

Run `make test` for regression checks. The [benchmark notes](docs/NAFEMS_BENCHMARKS.md) give the inputs,
mesh sizes and reference values for individual cases. For example, on the 0.05 m mesh the NAFEMS T4 heat
transfer case gave 18.2552 °C at point E against a reference of 18.25 °C. That agreement applies to this
case and mesh. See [numerical verification](docs/NUMERICAL_VERIFICATION.md), the [case scripts](tools/validation)
and the [validation guide](docs/VALIDATION.md) to reproduce and interpret the results.

## Licence and contributions

Ergaster is licensed under the [GNU Affero General Public License](LICENSE), version 3 or any later version
(`AGPL-3.0-or-later`). Commercial licences are available on request: grantwishes.contact@gmail.com.
[Third-party components](docs/DEPENDENCIES.md#third-party-licences) retain their own licences.

We use the Developer Certificate of Origin (DCO). Sign off each commit with `git commit -s`.
See [Contributing](CONTRIBUTING.md) for the workflow.
