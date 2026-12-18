# Engineering API v2

The API is project-owned C. No provider, account, model or MCP dependency is
needed. IDs and revisions are unsigned decimal **strings**, including `"0"` for
an absent reference. Numerical quantities use SI. Source expressions retain the
existing dimensional parser. The default document format is LAB 20. Transient dynamics and phase change use LAB 21. The Engineering API is v2 only.

Start `build/release/labctl serve --load build/two-wheel-rover.lab --socket
.local/agent/lab.sock` (create the socket parent first), or use `--stdio` instead
of `--socket`. The server loads an existing project. It saves only on an explicit
`project.save` call, to the host-authorized load directory. The writer lock rejects
a second host for that path. Stdio accepts one JSON object per line.

Every request has `jsonrpc:"2.0"`, a string or numeric `id`, `method`, and object
`params` containing `api_version:2`. Notifications and batches are not supported.
Unknown versions fail. Discovery needs no session:

```json
{"jsonrpc":"2.0","id":1,"method":"api.info","params":{"api_version":2}}
{"jsonrpc":"2.0","id":2,"method":"tools.list","params":{"api_version":2,"offset":0,"limit":8}}
{"jsonrpc":"2.0","id":3,"method":"tools.describe","params":{"api_version":2,"name":"device.set"}}
```

`tools.list` is paginated. One canonical registry supplies input/output schemas,
version, permissions, mutating classification and possible errors to every caller.

Create a session with `session.create`, `goal`, optional `provider`/`model`,
`permissions` bitmask and budgets (`max_calls`, `max_steps`, `max_experiments`,
`max_iterations`, `timeout` seconds). The response contains a random session token.
Permissions: READ=1, EDIT=2, SIMULATE=4, EXPERIMENT=8, RUNTIME=16, SAVE=32.
The default is 31; a host can cap this. Sessions may only downgrade permissions.

```json
{"jsonrpc":"2.0","id":4,"method":"tools.call","params":{"api_version":2,"session":"TOKEN","name":"draft.create","arguments":{}}}
{"jsonrpc":"2.0","id":5,"method":"tools.call","params":{"api_version":2,"session":"TOKEN","name":"entity.rename","expected_revision":"12","arguments":{"id":"1","name":"Motor Mount"}}}
```

Model edits go into a draft. `draft.diff` returns CREATE/UPDATE/DELETE and
SET_TRANSFORM records with old/new values.

**External clients of the desktop window.** In **Ask before applying** (the default),
finish any open transaction, inspect `draft.diff` and leave the draft for the person to review.
External `draft.commit` and `project.save` fail immediately with `error.data.code` equal to
`PERMISSION_DENIED`, even with EDIT and SAVE. No commit is queued. A completed draft
remains available after disconnect. Do not retry the commit or discard the draft.
For an Ask refusal, `error.data.hint` identifies the next local action. The same error code
can also mean a missing tool permission or an unknown session. Check the message and hint.
Ask also blocks external undo and redo, changes to stored results, `task.accept`, `task.reject`,
`task.cancel` and `task.purge`. The task workflow remains available with the usual permissions.
The client that claimed a task can still close its own run with `task.finish` and outcome `closed`.

`draft.save_as_variant` moves the draft's parameter edits into a variant inside that draft.
In Ask the person must publish the draft before a task can reference the variant by ID.
To propose an evaluated point directly, pass its recorded `attempt` index to `task.propose`.
Neither operation saves to disk.

For a delegated external task use `task.claim`, solve each point in the working draft and
record it with `task.attempt.record`. Call `task.propose` with an admissible attempt index
or `task.finish` without a proposal. Each ends the claim. If the task budget has already
ended the run, inspect its state and evidence before deciding what to report.
An external `task.run` may evaluate a local-engine task.
These calls update the journal and can mark the project unsaved. In Ask they publish no new
variant or stored results. At `PROPOSAL_READY`, leave the decision to the person on the task
card. `task.proposal` compares with the live baseline even while the draft holds a trial point.
`can_accept` describes the proposal's eligibility. It grants no permission to call `task.accept`.

Check the task decision with `task.inspect` using the task ID. Its `state` becomes `ACCEPTED`
or `REJECTED`. An accepted task keeps that decision after Undo. Check `run.proposal.in_baseline`
for whether the proposed values are present now. The task decision and the session status
are independent. A person can reject a trial draft and still accept the task proposal.

Use `session.inspect` for the working draft. An external client can see `READY` while the
person reviews the draft. Only a provider finishing its run produces `AWAITING_REVIEW`.
In the two-pane view **Accept** applies one undoable change and keeps the external session
open. Its `base_revision` advances to the new `live_revision` and `draft.diff` lists only
subsequent edits. A clean draft can also follow other live edits. If the outcome is unclear,
check the live model in a separate read-only session without a draft.

In the Assistant chapter **Apply** commits locally and finishes the session as `APPLIED`.
**Reject** finishes it as `REJECTED` and discards only pending edits. Previous approvals
remain in the project. Saving to disk is a separate action in the window.
`project.unsaved` reports pending changes across the project. An empty diff alone
cannot confirm approval or a save.

On a private host, or when the window permits a direct commit, `draft.commit` checks
the live base revision and publishes one Command Core history entry. `draft.discard` rejects the draft.
`transaction.begin/validate/commit/rollback` group candidate edits. Failure during
an active transaction rolls it back. Disconnect rolls back an open transaction;
a valid draft remains reviewable. `project.undo/redo` require `expected_revision`.

**Session lifecycle (Phase 24A, [AGENT_SESSIONS.md](AGENT_SESSIONS.md)).** A session reviews one candidate: READY (RUNNING, AWAITING_REVIEW with a provider) until `draft.commit` makes it
APPLIED, `draft.discard` REJECTED, `session.cancel` CANCELLED, or a budget or provider failure ENDED (the reason is the `status`). These four are final. Subject to the permission checks above, `session.cancel`, `draft.discard`,
`draft.commit`, `draft.create`, edits and transactions on a finished session fail with `INVALID_SESSION_STATE` and change nothing, and a second candidate needs a second session. A cancelled
or ended session keeps its draft frozen for `draft.inspect` and `draft.diff`. `draft.discard` without a draft fails (`CONFLICT`). Undo and redo never touch a session.

Tool results contain the inspected `revision`, `current_revision`, `result_id`
(command-created ID), and typed `data`. Lists use `items,total,next_offset`.
Record `.set` tools create when `id` is absent/zero and edit when it is present;
omitted edit fields retain their values. Arrays update supplied entries. `.list`
supports offset/limit, name prefix, type and part filters where relevant.
`.inspect` takes `id`. Unknown fields fail. Model validation is authoritative.

Record families: entity, parameter, feature, element, constraint, material,
material_pair, material_link, body, collider, joint, actuator, settings, net,
device, terminal, symbol, wire, controller, pin, signal, logic, sensor,
electrical_settings. `entity.set` creates; existing entities use rename,
reparent, transform and delete. A Part with a Feature Graph uses `part.create`.
`feature.set` supports Sketch/Extrude/Revolve/Linear/Radial/Mirror/Plane and the
v0.1 Booleans Union/Cut/Intersect (types 7..9: `input` = A, `reference` = B, no
expressions; evaluated only when the result is one sweep, refused with the reason
otherwise). `constraint.set` types 11 Fillet and 12 Chamfer round or cut one
line-line profile corner (`a` a line end, a polygon point or a rectangle with
`a_point` its corner 0..3; `expression` the radius or setback); a support or load
on the face a corner makes uses the constraint ID as its `element`
(docs/GEOMETRY.md, "Corners" and "Booleans").
CAD expressions, constraint kinds and electrical parameter slots use the versioned
model definitions documented in GEOMETRY, MECHANICS, ELECTRONICS and CONTROLLERS.

`simulation.create` freezes the selected definition. `step/run` schedule bounded
fixed steps; `status` polls diagnostics. `pause/reset` and runtime impulse/actuator
tools never alter editing history. `experiment.create` returns a session-local ID;
`experiment.run(id,steps)` schedules work, seals results on completion or failure,
and cannot rerun a completed record. Poll status, discover channels, then request
measure or compare statistics. Results retain the frozen project revision and
warning bits. `candidate.evaluate` assesses a completed channel's final objective
and peak threshold; it does not choose parameters or claim optimization success.

Errors are JSON-RPC errors with `data.code`, relevant `data.id` and recovery hint.
Revision conflicts are `PROJECT_REVISION_CONFLICT`; permission failures are
`PERMISSION_DENIED`. Budgets return `BUDGET_EXHAUSTED`; cancelled sessions return
`CANCELLED`; a lifecycle call that the state of the session does not allow returns `INVALID_SESSION_STATE`. Underlying model errors remain structured codes, never parsed logs.

Limits: 65,535 request bytes, 32 JSON nesting levels, 8,191 nodes, 262,144 response
bytes, 8 sessions by default in labctl or 64 in the window, 512 calls/session, 8 experiments/session, 64 records/page.
Export audits before restarting a full host. Request `session.audit` in pages;
arguments exceeding 4,095 encoded bytes are rejected before editing. No shell tool,
unrestricted file path tool, TCP listener or implicit network operation exists.


`draft.diff` supports offset/limit pages, including changed definition fields and
transforms. `device.parameter(id,name,value)` is a named-parameter convenience
using the same SetDevice command. Device inspection includes parameter names and
terminal net references; feature inspection includes evaluation diagnostics.
`experiment.store` publishes a completed run only under the host's authorized
project directory and requires SAVE_PROJECT. Agent runs cap stored results at one
million scalar values each; choose a sampling stride appropriate to the goal.
`candidate.evaluate` optionally accepts a separate `constraint_channel`, so a
speed objective can use a peak-current threshold. Statistics are sampled metrics.

## Thermal tools

The canonical registry now has 146 tools. The 126 pre-thermal schemas retain their
frozen API v2 digest. A separate thermal digest covers the 20 additive tools.
Each of `thermal.material`, `thermal.node`, `thermal.connection`,
`thermal.boundary`, `thermal.coupling`, `thermal.settings` has `.list`, `.inspect`
and `.set`. Set uses an optional decimal-string ID (omitted/zero creates), named
SI fields from `tools.describe`, and the shared Command Core. Lists support the
same bounded pagination as other records. `thermal.delete(id)` rejects surviving
references. Permission checks, transactions, revision guards, drafts, structured
diffs and one-step publish/undo apply unchanged.

`thermal.inspect(offset=0, limit=32)` returns evaluated capacity J/K,
analytic/derived flags, temperature K, warnings and thermal time for up to 64
nodes. It uses the session's frozen simulation if one exists; otherwise it
initializes the current candidate. Its `state` field distinguishes those cases.
Missing derived capacity is a structured evaluation/reference error, not a zero.
For a completed Experiment use `experiment.channels`, `.measure`, `.compare`.
Channel identity remains stable `(source ID, kind)`, not array position.

Example edit inside a draft (fixture IDs only):

```
thermal.connection.inspect {"id":"50"}
thermal.connection.set {"id":"50","conductance":1.0}
experiment.create {"stride":40}
experiment.run {"id":"1","steps":8000}
```

Discover output IDs and channel indices from responses. `tests/test_thermal_agent.py`
is an executable public-protocol example. Thermal warning bits are 1=temperature
limit, 2=validity range, 4=timestep accuracy in thermal inspection/channels; runtime
summary merges them shifted left 8 alongside the existing other-domain warnings.
A completed run can have status OK **and warnings**; success does not certify
model validity. Thermal model cards are available through `model_cards.list`.

Unix-socket transactions belong to the connection that starts them. Other
connections using the same session receive CONFLICT until that owner commits,
rolls back or disconnects. Closing an unrelated inspection connection cannot
rollback the owner's transaction. Keep one socket open for explicit grouped
transactions; ordinary independent tool calls may still use short connections.

## Structural API v2 additions (Phase 9)

Canonical records `structural.material`, `.study`, `.region`, `.bc`, `.load`
each expose `.list`, `.inspect`, `.set` (15 tools). Field descriptions, enums and
SI meanings are discoverable through `tools.describe`. New runtime tools:
`structural.mesh.inspect` (study ID), `structural.solve` (study ID and optional
completed `thermal_experiment` ID), `structural.result.list`, `.summary`, `.probe`,
`.compare`, `.store`, `structural.mode.list`, `structural.convergence`, and
`structural.delete`. Phase 9 registry: 171 (now 195); existing Phase 5/8 schema corpora are
unchanged. Solves require RUN_EXPERIMENT and consume its budget; mesh generation
requires RUN_SIMULATION. Persistent edits require a draft and EDIT_PROJECT.
No derived arrays enter project history.

```
{"name":"structural.study.set","arguments":{"id":"8","size":0.0045}}
{"name":"structural.solve","arguments":{"id":"8"}}
{"name":"structural.result.probe","arguments":{"id":"1","element":0}}
{"name":"structural.result.compare","arguments":{"a":"1","b":"2"}}
{"name":"structural.convergence","arguments":{"ids":["1","2","3"],"threshold":0.05}}
```

Wrap these arguments in the normal `tools.call` envelope/session. Result IDs are
session-local decimal strings, distinct from stable study IDs. Probe indices
are zero-based within the immutable mesh, never persistent BC references.
Summaries include revision/hash, mass (dedicated FEM integration), displacement,
raw stress, residual, equilibrium, quality, warnings and mode count. The public
`tests/test_structural_agent.py` demonstrates three CAD candidates, independent
refinement, comparison, store, commit/undo/redo and retained original result.
Structured failures include FEM_MESH_FAILED, FEM_BAD_ELEMENT,
FEM_SINGULAR_SYSTEM, FEM_NONCONVERGENCE, FEM_INVALID_MATERIAL,
MESH_UNSUPPORTED_GEOMETRY and existing REFERENCE_MISSING/AMBIGUOUS.

## Fluid tools (API v2 additive extension)

The canonical registry is exposed by `tools.list`; the original fluid group extended the accepted
171. Original, thermal and structural schema digests remain frozen unchanged;
`tests/fixtures/agent/api-v2-schema.sha256` freezes the new extension.

`fluid.medium`, `fluid.node`, `fluid.component`, `fluid.study`, `fluid.bc` each
provide `.set`, `.list`, `.inspect`. `.set` with id "0" creates; an existing ID
edits supplied fields through Command Core, in the active draft. Use discovery
for required creation fields, enum values, units and pagination. Remaining tools:
`fluid.network.inspect`, `fluid.network.solve`, `fluid.cfd.run`,
`fluid.result.list`, `.summary`, `.probe`, `.compare`, `.store`, `fluid.delete`.
The component type selects pipe, minor loss, valve or pump; node type selects
junction, infinite reservoir or tank. CFD boundaries/configuration are records,
not untyped raw-command strings.

Example tools.call arguments (inside an authorized session and draft):
```json
{"name":"fluid.component.set","arguments":{"id":"64","diameter":0.006}}
{"name":"fluid.network.solve","arguments":{}}
{"name":"fluid.cfd.run","arguments":{"id":"7","steps":1000}}
{"name":"fluid.result.probe","arguments":{"id":"1","i":4,"j":4}}
```
IDs are illustrative; inspect the current project first. `experiment.create/run`
executes the complete electrical/mechanical/thermal/fluid network path. Channel
kinds 300–305 are network diagnostics, 310–314 node state, 320–325 branch state.
No runtime step creates an undo entry. CFD run returns a frozen bounded snapshot;
optional `thermal_experiment` supplies held completed solid temperatures. It is
synchronous and honors session budgets; native UI cancellation is between batches.
Result summaries propagate warnings, scheme/version, grid hashes and staleness.
No shell/network capability was added. `tests/test_fluid_agent.py` is the public
inspect/draft/edit/experiment/measure/compare/commit/undo/redo acceptance example.

Network transition warnings are included in experiment/simulation warning bits
starting at bit16, and explicitly in network solve messages. CFD mass imbalance
warnings include the `CFD_MASS_IMBALANCE` name. Native network views invalidate
solved readings when the project revision changes; completed CFD snapshots retain
their definition and show staleness instead of silently changing.

Phase 11 numerical evidence: `structural.convergence` accepts `ids` (2–16 immutable
structural result IDs, coarse to fine) and optional relative `threshold` (default
0.05). It rejects changed designs, loads, temperature, or non-increasing mesh density.
`numerical_evidence` reports trend, confidence, warnings, and conditional
observed-order/Richardson/GCI values. `verification.suggest {"domain":"structural"}`
returns deterministic checks; supported domains also include thermal, electrical,
mechanics, fluid, cfd, and coupling. Suggestions do not certify a result.

## Numerical verification and spatial fields (API v2 additive tools)

- `verification.study.set/list/inspect`: versioned persistent definition.
- `verification.study.run`: isolated bounded refinement, result ID and evidence.
- `verification.result.inspect/compare/store`: immutable result review/storage.
- `verification.refine_mesh/refine_timestep`: update initial refinement coordinate
  through Command Core; run remains separate.
- `verification.result.inspect/model_warnings`: evidence per level, never guessed validity.
- `verification.suggest`: deterministic applicable checks for an existing domain.
- `thermal_fem.study.set`, `thermal_fem.bc.set` and corresponding list/inspect.
- `thermal_fem.solve`, `thermal_fem.result.list/summary/probe/store`.
- `structural.solve` optionally accepts `thermal_fem_result` for exact mesh mapping.

Example verification arguments for a known structural study:
`{"version":1,"target":"8","domain":0,"kind":0,"metric":0,"levels":3,
"initial":0.02,"ratio":2,"duration":1,"absolute_tolerance":1e-12,
"relative_tolerance":0.025,"name":"Bracket displacement"}`.
IDs come from discovery/project inspection, not hard-coded assumptions.

Each refinement consumes experiment budget; time stepping also consumes the step
budget. Failure consumes the remaining request step allowance conservatively.
A failed solve produces a structured error, not a successful evidence record.
Result IDs are session-scoped. Store requires SAVE_PROJECT and uses an application-
authorized directory; callers cannot supply arbitrary filesystem paths.

Transient thermal FEM studies melt and solidify materials that have a `thermal.phase` record (Phase 25B,
[THERMAL_PHASE_CHANGE.md](THERMAL_PHASE_CHANGE.md)): the summary carries a `phase_change` block and the probe a `liquid_fraction`.

Structural study type 4 is transient dynamics (Phase 25B, [STRUCTURAL_DYNAMICS.md](STRUCTURAL_DYNAMICS.md)): its settings
are the `structural.dynamic` record, its summary carries a `dynamic` block, and `structural.result.dynamic` pages the history.

`material.library.list`, `material.library.describe` and `material.library.apply` (Phase 25B, see
[MATERIAL_LIBRARY.md](MATERIAL_LIBRARY.md)) list the built-in materials and fluids, give every value with its standard
and basis, and create the records of one entry in the draft in a single transaction.

Structural element_order=2 selects T10; preconditioner selects scalar Jacobi (0),
shifted IC(0) (1), nodal block Jacobi (2), robust threshold LDLᵀ (3), or AUTO (4).
AUTO first tries the sparse direct Cholesky (`selected` 5, from 1000 DOFs) when its exact
estimate fits what the memory budget leaves after the solve, then robust threshold LDLᵀ;
the direct solve is refined against the physical true residual, so `iterations` counts its
corrections. Requesting 3 keeps the iterative path.
Structural result summaries and verification levels include `solver` evidence:
requested/selected policy, IC attempts/shifts, scaling/reordering, factor size,
actual backend, true residual, fallback attempts and matrix/factor reuse. Modal
mode lists include eigen residuals and per-mode outer/inner iteration counts. Fluid
nz>0 selects 3D, advection=1 minmod. `fluid.result.probe` accepts k and returns z/w.
The convergence-aware public-interface example is tests/test_verification_agent.py.
It rejects coarse evidence, verifies a lighter quadratic design, compares evidence,
and commits/undoes/redoes one draft transaction. Warnings and numerical assumptions
must remain visible when agents summarize results.

## Optional compute execution (Phase 12, API v2 additive extension)

`compute.inspect`, `compute.inspect`, and `compute.inspect` are
READ_PROJECT tools. `compute.backend.set` requires RUN_SIMULATION and accepts
`{"compute":"cpu"}`, `"cuda"`, or `"auto"`. It changes session execution policy,
not the project revision. No tool exposes CUDA buffers or launches. `compute.inspect` also reports `host_memory` (Phase 24A): `available_bytes`, `solve_budget_bytes` and
`solve_budget_source` (`fraction`, `environment` or `api`), the budget a structural solve is admitted against (see `MEMORY_BUDGET_EXCEEDED`), so a client can tell that a heavy study will not fit before it spends anything.

`structural.solve`, `thermal_fem.solve`, `fluid.cfd.run`, and
`verification.study.run` accept optional `compute` with the same enum. Omitting
it uses the session preference (initially CPU). Explicit unavailable CUDA returns
`COMPUTE_BACKEND_UNAVAILABLE`; allocation, kernel, unsupported-operation and
cancellation errors remain structured. Persistent editing still uses Command Core.

Using an existing authorized session and documented `labctl call` transport:

```sh
build/cuda/labctl call .local/agent/lab.sock TOKEN compute.inspect '{}'
build/cuda/labctl call .local/agent/lab.sock TOKEN compute.backend.set '{"compute":"auto"}'
build/cuda/labctl call .local/agent/lab.sock TOKEN structural.solve '{"id":"8","compute":"cuda"}'
build/cuda/labctl call .local/agent/lab.sock TOKEN verification.study.run '{"id":"12","compute":"cuda"}'
```

Use the socket path and session token obtained as in EXTERNAL_AGENTS.md.
Result summaries report actual backend, FP64, preconditioner, memory/transfer
counters and runtime/toolkit provenance. Numerical evidence reports whether an
explicit backend comparison was measured. A successful GPU solve alone never
sets equivalence PASS. Compute preferences are absent from project manifests.
The current v2 corpus freezes the complete registry; optional solve
arguments and new compute schemas have reviewed, separate digest updates.

## Phase 13 contract reset

Only API v2 is accepted. `project.inspect`, `simulation.status`,
`simulation.run`, `experiment.status`, `compute.inspect`,
`verification.result.inspect` and `structural.convergence` are canonical.
Former duplicate names are absent from discovery and return `NOT_FOUND`.
The complete current schema digest and obsolete-name rejection corpus live under
`tests/fixtures/agent/api-v2-*`; no v1 adapter is retained.

## Nonlinear structural tools (API v2)

Current persistent `.set/.inspect/.list` records: `structural.nonlinear`,
`structural.plastic`, `structural.property`, `structural.path`, `structural.contact`.
All edits use Command Core and draft permissions. `structural.solve` handles type 2
on CPU; explicit CUDA requests fail rather than claiming CUDA execution.
`structural.result.nonlinear` returns accepted/rejected increments, residuals,
plastic/work/Jacobian evidence and, since Phase 23D, a `stability` object (solver used and requested,
`inertia_available`, `stability_verified`, `stable_path`, `summary`, policy, termination, counters, direct-factor size,
`solver_note` and the `critical_point` bracket `load_factor_lower/upper` with the change of negative eigenvalues; the nature of
the point is explicitly not classified); `structural.curve` returns paged path history with `negative_eigenvalues`,
`quasi_null_pivots`, `stability` and `minimum_scaled_pivot` per increment; `structural.solve` reports `complete` and
`termination` (`COMPLETE` / `CRITICAL_POINT`; the same field is on `structural.result.summary`, `structural.result.nonlinear` and its `stability` object, and `NumericalEvidence` carries `termination` and `path_complete`). A path that stopped at a critical point is a successful solve with `complete = false`, no field of it means converged or verified, and the evidence warning `CRITICAL_POINT` (16384) caps the confidence at POOR and blocks `evidence_verified`. A run that ends as `NONLINEAR_STEP_TOO_SMALL`, `NONLINEAR_MAX_ITERATIONS` or `NONLINEAR_NONCONVERGENCE` publishes no result: the error `data` carries `termination` (`STEP_TOO_SMALL`, `MAX_ITERATIONS`, `NO_CONVERGENCE`), `complete = false` and `result = null`; `STEP_TOO_SMALL` is not an estimate of the capacity;
`structural.result.contact` exposes nodal gap/pressure. Element probes expose all
raw nonlinear quadrature values separately from the weighted element summary.
`verification.study.set` kind 4 requests load-step refinement; kind 0 and 2 retain
mesh/tolerance semantics. Agents must inspect convergence and refinement evidence
before accepting a candidate. `tests/test_nonlinear_agent.py` exercises two CAD
candidates, immutable comparisons, load-step evidence and hot material response.

`thermal_fem.solve` optionally takes a structural `plastic_result` session ID and
`duration_s` for the explicit one-way heat pulse. The duration must equal the
thermal transient duration, and source and target reference meshes must agree.

## Advanced fluid execution

Engineering API v2 remains the only API. `fluid.study.set` groups flow model,
SST k/omega/Pr_t/floors/relaxation and ideal-gas gamma/R/absolute pressure/CFL.
The current registry has 238 tools; schema identity is frozen by the API test.
`fluid.cfd.run` accepts optional `initial_result` to continue a matching immutable
snapshot. A changed study or project definition is rejected as stale. Previous
snapshots stay unchanged and continuations consume normal session budgets.

`fluid.result.summary` separates steady convergence, SST transport convergence,
wall validity, clipping and viscosity ratio. Gas summaries include Mach and
conservative mass/momentum/energy balance. Probes include model fields with SI
units; unavailable physics is not supplied by a guessed model.

`fluid.interface.set/list/inspect` define semantic planar surfaces. `.preview`
reports mapped force, moment and heat; `.transfer` solves the target structural
or thermal FEM study and returns its normal result ID. Both use `id` for the CFD
result and `interface` for the definition. Source hashes/time/result provenance
remain available on destination result summaries and in stored results.

`tests/test_advanced_fluid_agent.py --full` compares pressure-gradient-driven
cooling candidates at a fixed 320 K component wall. It rejects early
unconverged snapshots and requires steady transport, valid wall y+ and thermal
balance before comparing heat removal and pumping power. The short default
workflow tests rejection and immutable continuation, not the long DNS regime.

`fluid.result.wall_thermal` takes a result `id`, exterior `face`,
`reference_temperature_K`, `reference_length_m` and `reference_speed_m_s`.
It returns solved heat into fluid, wall temperature, Re/Pr and effective h/Nu.
No hidden bulk-temperature or hydraulic-diameter convention is imposed.
`coefficient_defined=false` means the temperature difference is too small.

The CFD summary's existing `wall_force_available` flag refers to its automatic
all-wall diagnostic (currently 2D). It does not disable semantic selected-surface
`fluid.interface.preview`/`transfer`, which support bounded 2D/3D planar mapping.

## Structural idealization (API v2)

Current typed records include `structural.section` and `structural.idealization` with
inspect/set/list/delete operations through Command Core. `structural.section.properties`
evaluates CAD-linked dimensions, area, centroid, Iy/Iz/J and shear areas in SI, with a
torsion-approximation flag; for I and channel sections an `open_section` object carries the thin-wall shear-centre offset and warping constant (`used_by_beam_element: false`: the beam axis is the centroid axis with Saint-Venant torsion only). `structural.study.set` selects idealization and analysis type.
Existing solve/mesh/result/probe/mode tools handle beam/shell. Buckling mode lists return
`buckling_factors`, not frequencies. Result probes expose rotations, beam end actions,
shell membrane/bending resultants and top/mid/bottom stresses. Results explicitly remain
model-unverified until separate evidence is assessed.

`structural.result.compare` supplies frozen CAD/material/section identity and equivalent
load/support definitions. A false identity field forbids treating differences as pure
fidelity error; even true identity requires an engineering applicability assessment.
`tests/test_reduced_agent.py` exercises section oracles, invalid-edit rollback, cross-model
comparison and draft discard. No provider, network or unrestricted shell is added.

Buckling `structural.mode.list` reports the preload study and residual, reference net
force resultant, and each factor's corresponding critical net resultant. The factor
multiplies the entire frozen load pattern: a balanced pattern can have zero net force
and still have a meaningful factor. These values are not nonlinear collapse strengths.
The API Model Cards include TimoshenkoBeam, BeamSectionStress, MITC4Shell,
ShellSurfaceStress, LinearBuckling and StructuralIdealization.

## Phase 19 verification tools

`structural.result.region` returns RAW element-centroid stress statistics over an **explicit SI box**
(`lo`, `hi`; `axis` 0–2 normal stress or 3 von Mises; `statistic` maximum/mean/percentile) together with
the measure-weighted section displacement of the nodes inside it, the recovery error indicator for shells,
and the **global raw peak with its position, origin (SUPPORT, LOAD_INTRODUCTION, OTHER) and whether it lies
inside the region**. Nothing is excluded unless the caller states the box. A thin node slab with no element
centroid returns the displacement alone.

`structural.result.probe` accepts `recovered: true` for a shell element and returns the four RECOVERED corner
values *next to* the raw record, always with `stress_semantics` (frame axes, sign convention).

`structural.fidelity.compare` takes up to three result IDs (`beam`, `shell`, `solid`) of one design revision
and explicit section/stress boxes. It first classifies the equivalence preconditions (mass, section
properties, resultant load, support reaction) and then the response (end-section displacement, strain energy,
free-field axial stress, first frequency, critical buckling factor, solve time). Each pair
(`shell_vs_beam`, `solid_vs_shell`, `solid_vs_beam`) carries the relative difference, the declared
discretization and model allowances and one class: `AGREEMENT`, `DISCRETIZATION_DIFFERENCE`,
`EXPECTED_MODEL_DIFFERENCE`, `IDEALIZATION_MISMATCH`, `UNEXPLAINED`, `NOT_APPLICABLE` or (I and channel sections) `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`, a Beam limitation explained by the closed-form Vlasov model and not a candidate failure. Optional `beam_modal` / `shell_modal` results pair beam and shell modes by shape. No correction factor.

`verification.study.run` returns, for every level, the RAW stress record (global peak, region mean and
percentile, recovery error, peak position and origin) and the tracked-mode record (sorted rank, MAC to the
previous level, runner-up MAC, flags, and since Phase 20 `cluster_size`, `identity_span`, `subspace_min`, `subspace_mean`, `load_zone_energy`, `drift`, `split`, `merged`), and for the study `stress_evidence.status`, `mode_tracking.status` and `mode_tracking.cluster` (`members`, `window`, `complete`, `splits`, `merges`, `subspace_minimum`),
`dropped_levels` and `evidence_verified`. A singular peak, an uncorrelated mode or an unconverged metric is
never `evidence_verified`. `structural.solve` and `verification.study.run` accept `timeout_s`: the solver polls
the deadline between iterations and returns a clean `CANCELLED` (the host survives), which AutoDesign maps to
`TIMEOUT`/`MODAL_TIMEOUT`.

Records: `structural.bc` and `structural.load` gained `hx hy hz` (selector 4 box half extents); loads gained
type 6 (resultant spread uniformly over the selected edge length or facet area); `verification.study` gained
`axis`, `statistic`, `percentile` and the region box `x0 y0 z0 x1 y1 z1`.

## Stress classification lines (Phase 23E)

`structural.stress.scl {id,start,end,axial,samples}` linearizes a linear solid result through a wall thickness (membrane of the six components, in-plane bending, von Mises of the membrane and of membrane + bending on both faces,
the peak reported as `NOT_ASSESSED`; `samples` 0 is the exact element-by-element integration, an even count a Simpson diagnostic). `structural.submodel.scl.series {ids,lines,tolerance}` evaluates up to 64 lines (nine numbers each:
start, end, axial) on 3–16 refined local results and returns, per line, the per-level quantities and the NumericalEvidence (levels, trend, criterion, GCI, stress status and increment ratio) of the membrane+bending and membrane
series. `structural.submodel.evidence` accepts metrics 4 and 5 (the same series for one line) and an `axial` vector. The rules of the method and of the local gate are in the
[certification policy](AUTODESIGN_CERTIFICATION_POLICY.md#i4-local-stress-policy-phase-23e). Evidence now carries `termination` and `path_complete` and the warning `CRITICAL_POINT` (16384); the evidence warning
list prints every bit (4096 and 8192 were missing in Phase 23D).

### Phase 23F additions

* `structural.study.set` takes the thin-wall mesh controls `thin_layers` (0 off, 2–32), `thin_growth`, `thin_min`, `thin_max`, `thin_flat_axial`, `thin_flat_plane` (0 = the default recipe; see [FEM meshing](FEM_MESHING.md)).
  `structural.mesh.inspect` adds the measured quality: `thin_layers`, `aspect_ratio_max` / `_mean`, `dihedral_min_deg` / `_max_deg`, `scaled_jacobian_min`, `minimum_altitude_m`, `aspect_histogram`.
* `structural.stress.section {id,position,axis,origin}` returns the resultant (`force_N`, `moment_Nm` about `origin`, `area_m2`, `elements`) of the stress over a complete cross-section plane of a solid result; by equilibrium it
  equals the external force and the moment of the loads on the part beyond the plane. Evidence of the adequacy of the mesh, not a gate. `structural.stress.scl` reports `integration.local_size_m` and `local_elements`:
  the longest corner edge among the tetrahedra crossed by the line or within one wall thickness of it. In `structural.submodel.scl.series` each level carries `local_size`, `local_elements` and `layers`, and its
  `resolution` is the layer thickness of a thin-wall ladder (the requested size otherwise).
* `structural.solve` and `structural.submodel.solve` take `memory_budget_mb` (0: automatic). Before the matrix is allocated the memory of the solve is estimated from its exact sparsity pattern
  (`lab_structural_estimate_bytes`) and compared with the budget (default half of the available memory, `LAB_SOLVE_MEMORY_MB` / `LAB_SOLVE_MEMORY_FRACTION`): above it the call fails with
  `MEMORY_BUDGET_EXCEEDED: <estimate> GiB … budget <budget> GiB`. The summary reports `memory_estimate_bytes` and `memory_budget_bytes`; the budget is the one in force when the solve started, frozen with the result (Phase 24A: it used to be recomputed from the free memory at every `structural.result.summary`, so the summary of an immutable result differed from the solve response of a moment before). A result loaded from disk reports 0 (not recorded).
* Project format `LAB 15` (the study record has six more fields), evidence container `LABVER08` (`local_size` per level), mesher version 4 (5 since Phase 23G); both forward-only.

### Phase 23G additions

* Mesher version 5: the meaning of the thin-wall controls changed (`thin_min` the near-zone cell factor, `thin_max` the far-field cap, `thin_flat_axial` / `thin_flat_plane` the free-side / sleeve-side near zones in thicknesses of the thickest wall; defaults 1.2, 1.5, 4, 5, 2); see [FEM meshing](FEM_MESHING.md).
* `structural.submodel.scl.series {ids,lines,tolerance,nodal_half_width}`: every level carries `nodal`, the traction components of the section from the nodal forces of the elements on the free side when the line lies on a conforming mesh plane (`conforming`, `plane`, `plane_offset`, `half_width` — default half the thickness —, `strip_area_m2` (the integral of the interpolated tent over the plane: the weight of the strip in a width average), `strip_nodes`, `membrane_vm`, `membrane_bending_vm`, `surface_vm`, `traction_m` and `traction_b` (t1t1, t1t2, t1n)); `{"conforming":false}` otherwise.
* `structural.stress.plane {id,position,axis,origin}`: the traction resultant of a complete mesh plane from the nodal forces (`traction_force_N`, `traction_moment_Nm`) against the same quantity from the nodes beyond it (`beyond_force_N` = sum of reaction + force; equal to round-off, `identity_force` / `identity_moment`), with the loads and the reactions beyond (`applied_beyond_N`, `reaction_beyond_N`).
* `structural.mesh.quality {id,lines,radius,near_threshold,far_threshold}`: the scaled Jacobian of the tetrahedra of a solid result against up to 4096 segments (six numbers each; a call keeps 4095 bytes of arguments, so the certification sends batches of 24): the minimum overall (`scaled_jacobian_min`) and within `radius` of a segment (`near_scaled_jacobian_min`, `near_elements`), the number below the near threshold among the near ones and below the far threshold anywhere.

### Phase 23H additions (arc-length path following)

* `structural.nonlinear.set` takes `control` (0 `structural.path`, 1 `arc_length`) and the arc-length settings `arc_initial`, `arc_minimum`, `arc_maximum`, `arc_iterations`, `arc_load_scale`, `arc_lambda_target`, `arc_max_displacement`,
  `arc_max_steps`, `arc_max_path`, `arc_allow_negative`, `arc_max_critical`, `arc_branch_switch`, `arc_localization` (all zero = the previous behaviour; see [nonlinear structural mechanics](NONLINEAR_STRUCTURAL.md)). Under `control = 1` the study
  must be a nonlinear shell study, the solver must not be iterative, `structural.path` records are refused (also when created afterwards), non-zero prescribed displacements are refused when the study is solved, and at least one termination criterion is required.
* `structural.solve` / `structural.result.summary` / `structural.result.nonlinear` `termination` has the new values `LAMBDA_TARGET`, `MAX_DISPLACEMENT`, `MAX_STEPS`, `MAX_PATH_LENGTH`, `LAMBDA_NONPOSITIVE`, `MAX_CRITICAL_POINTS` (the requested stops, `complete = true`) and
  `ARC_STEP_TOO_SMALL`, `ARC_NO_CONVERGENCE`, `ARC_CAPACITY` (a valid **partial path** is published with `complete = false`; the message names the cause, for example a force tolerance below the noise floor of the model).
* `structural.result.nonlinear.arc_length` (null under path control): `load_scale`, `final_branch`, `critical_point_count`, `target_error`, the norm and sign rule used, `counters` (factorizations, cutbacks, `pivot_step_changes`, jump and turn rejections, unknown-inertia points, localization and target probes),
  the `thresholds`, one entry per branch (`role`, `status` OK / SUSPECT / FAILED / NOT_REQUESTED, points, termination, arc length and the `switch` checks: `xi`, distance from the fundamental path, expected and observed negative eigenvalues) and one entry per
  `critical_points`: `type` (`LIMIT_POINT`, `SIMPLE_BIFURCATION`, `MULTIPLE_BIFURCATION`, `INDETERMINATE`), `tests_agree`, `load_factor` (+ `load_factor_extremum`, lower and upper bracket), arc length and bracket, the increments on both sides, `localization` (probes, width, tolerance), the three
  `tests` (algebraic `rho` at both ends, geometric sign change of `d lambda / d s`, inertia change) with their values, the `eigenvalues` (`mu` at both ends, the second eigenvalue, Ritz residual, `near_degenerate`, `degeneracy_unknown`, predicted distance to the next one in steps), the
  `quadratic_coefficient`, the factorization `growth` and the stored `mode`. `structural.result.nonlinear.stability.critical_point.nature` is the type of the first critical point.
* `structural.curve` adds, for arc-length results, per increment: `branch` (0 fundamental, 1 along `+mode`, 2 along `-mode`), `arc_length`, `arc_step`, `dlambda_ds` (the load component of the unit tangent normalised by `load_scale`; its sign is the geometric test), `determinant_sign`, `bordered_sign`
  (`sign(det K) * sign(d lambda / d s)`, constant on a regular stretch), `rejection_reason`, `schur`, `step_jump`, `tangent_cosine`, `growth`, `constraint_residual`, `bordered_residual`. Rejected attempts stay in the history with `accepted = false`.
* `structural.result.critical_mode {id,index,offset,limit}`: the stored eigenvector of critical point `index` (`K phi = mu W phi`, unit norm in the scaled metric), `limit` nodes per page (at most 256), six values per node.
* `verification.study.set` / `.run`: metric 11 is the load factor of critical point number `axis` (0 to 3) of an arc-length path; `kind = 4` on an arc-length study refines the arc length (`arc_initial = arc_maximum = initial / ratio^level`). The level stability is that of the path up to the first critical point.
* Project format `LAB 16` (the nonlinear record has fourteen more fields), nonlinear payload `LABNL004`; both forward-only. The evidence container is still `LABVER08`. (Phase 25A: `LAB 20`, `LABNL005`, `LABVER09`; see the section on plasticity below.)
* Phase 23H-close, partial paths: `numerical_evidence.termination` names the first level that did not end by a requested stop (`CRITICAL_POINT` for a load-controlled path, `ARC_STEP_TOO_SMALL`, `ARC_NO_CONVERGENCE` or `ARC_CAPACITY` for a partial arc-length path; `COMPLETE` when every level ended by `COMPLETE` or a requested stop),
  each level of `stability_evidence.levels` carries its own `termination`, and `stability_evidence` counts `critical_point_levels` and `partial_path_levels`. A partial arc-length level raises the warning `PARTIAL_PATH` (a critical point still raises `CRITICAL_POINT`); both cap the confidence at `POOR`, set `path_complete = false` and `evidence_verified = false`.
  `structural.result.nonlinear.stability.stable_path` is true for a stable run that ended by a requested stop (it was false for every arc-length run) and `summary` is `PARTIAL_PATH` for a path that stopped on a failure.

## Phase 24B additions (requirements, variants, asynchronous solves)

The registry has 283 tools (the schema digest in `tests/fixtures/agent/api-v2-schema.sha256` was refrozen with the change). The project format is `LAB 17`
([PROJECT_FORMAT.md](PROJECT_FORMAT.md)). Real responses of every tool below are in [PHASE24B_HANDOFF.md](PHASE24B_HANDOFF.md).

**Requirements** ([REQUIREMENTS.md](REQUIREMENTS.md)). `requirement.set|list|inspect` are the record tools (the Command Core, `draft.diff`, undo and redo apply). Besides them:

* `requirement.delete {id}`.
* `requirement.parse_limit {quantity (0 stress, 1 displacement, 2 buckling factor, 3 frequency, 4 maximum temperature, 5 mass), text}`: a limit text with its unit (`"150 g"`, `"184 MPa"`, `"3"`) to SI, or the refusal: a unit of another quantity is refused.
* `requirement.evaluate {id?, variant?, offset?, limit?}`: for each requirement the `verdict` (`MEETS` | `FAILS` | `UNDETERMINED` | `NOT_EVALUATED`), a `title` that never claims more than its `scope`, the `margin`
  with its band, the `confidence` (level and explanation), the governing case and per case the value with its band, the conservative and optimistic ends, `why` (the reason code) and `why_text`, `stale`
  and the structured `scope` (`verified[]`, `not_verified[]`). It solves nothing: it judges the results the session holds, for the definition of the baseline or of `variant`.
* `requirement.attention {variant?}`: the failing requirements, then the undetermined ones, worst margin first; the ones not evaluated listed apart with the reason; counts of each verdict.

**Variants** ([VARIANTS.md](VARIANTS.md)). `variant.set|list|inspect` (record tools), `variant.delete {id}`, `variant.promote {id, keep_previous?}`, `variant.compare {variants?, id?}` (read only),
`draft.save_as_variant {name, note?}` (an edit of the draft). `structural.solve` and `verification.study.run` take an optional `variant`.

**Asynchronous solves** ([ASYNC_SOLVES.md](ASYNC_SOLVES.md)):

* `solve.start {kind: structural | verification | thermal_fem, id, variant?, compute?, timeout_s?, memory_budget_mb?}` returns at once with the `job`, its `state` (`RUNNING` | `QUEUED`), the experiments it
  reserved (`reserved_experiments`), the `definition_hash` and `revision` of the snapshot it runs on. Permission: solve. The memory budget is **per job** and frozen at start (0: automatic); jobs do not share one.
* `solve.status {job?}`: one job (`state` `QUEUED` | `RUNNING` | `SUCCEEDED` | `FAILED` | `CANCELLED`, `phase`, `progress {done,total,fraction,level,levels}`, `elapsed_s`, `cancel_requested`,
  `deadline_exceeded`, `polls`, `stale`, and on success `result {id, kind, read_with}`; on failure `error`) or, without `job`, all of the session's jobs with `running` and `pending_experiments`.
  A finished result is published into the session by this call. **`stale` is decided against the definition at the moment of the call**, never when the job ended. A control call: it answers after the
  session was cancelled or ended, and it is not written to the audit trail (a poll is not an action).
* `solve.cancel {job}`: raises the cooperative cancel flag; idempotent. A cancelled job publishes nothing and gives its experiment back.
* The experiment budget is reserved while a job runs: a start that would exceed `max_experiments` is refused with `CONFLICT`.

Not changed: every synchronous tool, error code and state of [AGENT_SESSIONS.md](AGENT_SESSIONS.md).

## Phase 24C additions (tasks)

The registry has 300 tools after Phase 24C (311 after 24D, see below). The project format was `LAB 18` then: the TASK record and the journal of runs and attempts ([PROJECT_FORMAT.md](PROJECT_FORMAT.md)). The model, the
state machine and the reasoning are in [TASKS.md](TASKS.md); the engine in [TASK_ENGINE.md](TASK_ENGINE.md); real responses of every tool below in [PHASE24C_HANDOFF.md](PHASE24C_HANDOFF.md). New error code:
`INVALID_TASK_STATE` (a `CONFLICT` whose message starts with it: the event is not allowed in the state of the task; nothing changed).

| tool | permission | meaning |
|---|---|---|
| `task.set {id?, name, sense (reach \| minimize \| maximize), objective (mass \| variable), objective_variable?, engine (local \| external), variables[], requirements[], max_evaluations, max_seconds}` | edit (an edit of the draft) | creates or edits a template. A variable is `{parameters[ID], lo, hi, step, safer (up \| down)}`: `lo`, `hi`, `step` are SI numbers or strings with a unit that fits the parameter (`"1.2 mm"`); `safer` is required: the direction in which the requirements are easier to meet. Refused: a range that is not a whole number of steps, a requirement without a verification study (one solve is never a verdict), a missing reference, an edit of a task that has left DRAFT (`INVALID_TASK_STATE`) |
| `task.list {offset?, limit?}` | read (control: not counted, not audited) | the tasks with their state, then the runs whose template was deleted (`template_present: false`); `journal_serial` |
| `task.inspect {id}` | read (control: not counted, not audited) | definition (variables with `points`, `kind`, `safer`; requirements; budget), state, and the `run`: engine, declared client (`client_declared`, `identity_note`), evaluations, attempts, `reason`, `search_end`, `monotone_violated`, `stale` and `stale_reason`, the `assumption`, the `summary` in words, the `note`, the `proposal`; `progress` of a local run in flight |
| `task.attempts {id, offset?, limit?}` | read | the attempts: values, grid indices, `admissible`, `failed`, objective, mass, `reason`, and per requirement the verdict, `why`, `why_text`, confidence, value with its band, limit, margin and the **scope** (`verified[]`, `not_verified[]`) |
| `task.proposal {id}` | read | the proposal of a finished run: the variant (`exists`), the values, `in_baseline`, `stale`, `can_accept`, the changes parameter by parameter (current, proposed, expression) and the evidence |
| `task.point {id, index[]}` | read | the expressions to set for a grid point and the `definition_hash` the results of a session must carry to count for it |
| `task.run {id, parallel?}` | edit + experiment | the deterministic engine of the core, stepped by the host; billed to the task budget, not to the session; one local run per host; poll `task.inspect` |
| `task.cancel {id}` | edit | cooperative: the evaluation in progress is dropped, the attempts recorded are kept; also ends a claimed run |
| `task.claim {id, client, version?}` | edit | an external agent takes the task over; the declared identity is recorded (unverified) and the project and requirements are frozen for the run |
| `task.attempt.record {id, client, index[] \| baseline: true}` | edit | the core judges the point against the frozen requirements on the results of **this session** for exactly that definition; the client supplies results, never a verdict |
| `task.propose {id, client, attempt \| variant}` | edit | `attempt` selects a recorded point (new variant deferred until local Accept in Ask). `variant` references a published variant, which must be exactly the variables of the task at the values of a recorded **admissible** attempt |
| `task.finish {id, client, outcome (no_solution \| closed), note?}` | edit | ends a claimed run without a proposal |
| `task.accept {id}` / `task.reject {id}` | edit | the decision on a proposal ([TASKS.md](TASKS.md): one undoable step on acceptance. Reject keeps any existing variant) |
| `task.clone {id, name?}` / `task.delete {id}` | edit (an edit of the draft) | a copy of a template as a new DRAFT; deletion (refused while RUNNING; the run stays in the journal) |
| `task.purge {id}` | edit | removes the run and attempts of a task whose template is gone: the only way the journal gives room back |

Journal entries do not advance the model `revision`. Publishing a variant or accepting a change advances it and can make older drafts stale. Everything
the session does not own is read from the live editor (`task.list`, `task.inspect`, `task.attempts` answer the same from any session).

## Phase 24D additions (results of the project, unsaved changes, idealization, limits)

The registry has 311 tools (the schema digest was refrozen). The project format is `LAB 19` ([PROJECT_FORMAT.md](PROJECT_FORMAT.md)). The contracts are in [RESULT_STORE.md](RESULT_STORE.md) (ownership, validity, retention,
unsaved changes), [IDEALIZATION.md](IDEALIZATION.md) and [AGENT_SESSIONS.md](AGENT_SESSIONS.md) ("Limits and resources"); real responses of every tool below in [PHASE24D_HANDOFF.md](PHASE24D_HANDOFF.md). New error code:
`RESOURCE_BUDGET` (a `CONFLICT` whose message starts with it: the results held in memory reach the budget of the host; nothing was started).

| tool | permission | meaning |
|---|---|---|
| `project.unsaved {}` | read (control: not counted, not audited) | one contract for "something changed since the last save or load": `unsaved`, which of `project` / `journal` / `results`, `content_serial`, `saved_serial`, `saved_known`. `project.inspect` carries it as `unsaved`; `project.save` answers with it |
| `result.list {kind?, study?, only_current?, offset?, limit?}` | read | the results the project keeps: kind, study, evidence, dependency, `validity` (`current`, `current_for` the baseline and which variants, `superseded`, `producer_current`, `reason`), producer, bytes, created, `state` (loaded, saved, deleted, unreadable and why) |
| `result.inspect {id}` / `result.usage {}` | read | one entry; what the results occupy (by kind, not current, pending deletion, unsaved in memory, free space of the volume, the policy in words) |
| `result.delete {id}` / `result.restore {id}` | edit | the only way a result leaves the project: hidden at once, files removed at the next save, restorable until then |
| `result.keep {kind, id}` | edit | a result of THIS session becomes the project's (a copy) when it is current for the baseline or a variant; `draft.commit` does it for every such result and answers `results_kept` |
| `result.unload {}` | edit | frees the memory of the stored results that are on disk; they stay in the project |
| `host.resources {}` | read (control) | sessions used / allowed, experiments per session, the memory the results of the sessions and of the project occupy against the budget, the space the results take on disk |
| `structural.idealization.assess {part, question?}` | read | the rule of the core: beam above 8 times, beam for buckling, otherwise solid; the numbers |
| `structural.study.assumptions {id}` | read | material, supports, loads, idealization (kind, rule, warning), mesh and solver, convergence evidence, generated from the records |

`structural.study.set` answers with the idealization the study has now and its warning, and records a change of `idealization` that does not state `idealization_rule` as the person's own. The scope of every verdict
(`requirement.evaluate`, `variant.compare` rows) carries `scope.idealization`. `requirement.evaluate` and `variant.compare` look for results in the session first and then in the project. `session.inspect` reports
`max_experiments` and `retained_bytes`; `labctl serve` takes `--max-sessions`, `--max-experiments` and `--results-memory-mb`.

## Phase 25A additions (plasticity of the shell, the collapse requirement, time in the journal)

Document format `LAB 20`, nonlinear payload `LABNL005`, evidence container `LABVER09`, schema digest refrozen (312 tools). Everything else is additive; nothing of API v2 was removed or renamed.

* `structural.plastic.set {material, yield, hardening, plastic_limit, heat_fraction}`: now accepted for a **shell** study (a region of a nonlinear shell study whose material has a plastic record is a layered J2 shell,
  [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)); still refused for beams and for geometric (large-strain) solids. `plastic_limit` is the allowable equivalent plastic strain of the **collapse** judgement; its source goes in the
  `provenance` of the structural material.
* `structural.nonlinear.set {shell_layers}`: 0 (default 11) or 3 to 41 layers through the thickness. `arc_branch_switch` is refused when the study has a plastic material.
* `structural.result.nonlinear` gains `plasticity`: `layers`, `maximum_equivalent_plastic_strain`, `maximum_total_strain` (+ `total_strain_field`, 5 %), `transverse_shear_ratio` (+ note), `corner_points`,
  `displacement_planes` and **`collapse`**: `event` (`NO_EVENT | LIMIT_POINT | BIFURCATION | UNCLASSIFIED | DUCTILITY`), `event_confirmed`, `collapse_load_factor`, `lower_bound`, `event_bracket`,
  `first_yield_load_factor` (+ bracket), `load_factor_reached`, `load_factor_stable`, `stability_unknown`, `ductility {allowable_plastic_strain, reached, load_factor}`, `plastic_strain_at_collapse`,
  `total_strain_at_collapse`, `transverse_shear_ratio_at_collapse`, `energy_balance` (+ note), `path_complete`, `stalled`, `meaning`. `collapse` is `null` when the result has no plastic path.
* **`structural.result.plastic {id, offset, limit}`** (read): the plastic field paged by element: for each the largest equivalent plastic strain through the thickness and the centroid (m); `plastic_elements`, `elements`,
  `maximum_equivalent_plastic_strain`, `next`.
* `structural.result.probe` reports, for a shell element of a plastic result, the layers of its Gauss points (equivalent plastic strain, dissipation, plastic work). `structural.curve` increments carry `dissipation_J`,
  `yield_ratio` and the plastic work and strain.
* `requirement.set {quantity: 6 (collapse_factor), sense: 1, limit, ...}` with a mesh ladder of `verification.study.set {kind: 0, metric: 12}` (at least three levels); `requirement.evaluate` returns the verdict, its
  `lower_bound` flag and the five new scope codes (`elastoplastic_j2`, `large_rotations`, `collapse_lower_bound`, `not_fracture`, `not_local_instability`), [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md).
* **Time in the task journal.** The `run` object of `task.inspect` carries `times: {started, finished, decided}` and every attempt (`task.attempts`) an `at`; each is `null` (not recorded) or
  `{epoch_s, utc}` (seconds since the epoch and ISO 8601 UTC). They never decrease along a run ([TASKS.md](TASKS.md)).
* **The proposal has its results.** After a run that proposes a variant, `result.list` shows the verification results of the baseline and of the attempt that generated the proposal as current for the baseline and
  the variant respectively; `requirement.evaluate` with `variant` judges the variant from them ([TASKS.md](TASKS.md)).

## Phase 25B additions (material library, transient dynamics, phase change)

Document format `LAB 20`, or `LAB 21` when a project holds transient-dynamics or phase-change records; schema digest refrozen
(322 tools). Everything else is additive; nothing of API v2 was removed or renamed.

* **`material.library.list`, `material.library.describe`, `material.library.apply`**: the built-in library of 26 materials and
  fluids with their sources; `apply` writes the records of a library entry into the draft ([MATERIAL_LIBRARY.md](MATERIAL_LIBRARY.md)).
* **`structural.dynamic.set`, `structural.dynamic.list`, `structural.dynamic.inspect`**: the transient settings of a study of
  type 4 (Newmark, Rayleigh damping). **`structural.result.dynamic {id, offset, limit}`** (read) pages the time history
  ([STRUCTURAL_DYNAMICS.md](STRUCTURAL_DYNAMICS.md)).
* **`thermal.phase.set`, `thermal.phase.list`, `thermal.phase.inspect`**: the solidus, liquidus and latent heat of a thermal
  material; `thermal_fem.result.summary` gains a `phase_change` block ([THERMAL_PHASE_CHANGE.md](THERMAL_PHASE_CHANGE.md)).
* **Solver choice.** AUTO now takes the direct Cholesky for structural linear, modal and buckling solves when its memory
  estimate fits the host budget; the evidence reports it as `selected` 5 ([PHASE25B_REPORT.md](PHASE25B_REPORT.md)).
