# Current project and result formats

Phase 13 intentionally resets compatibility. Phase 15 adds advanced fluid and semantic interface records; only the current project format (LAB 20, or LAB 21 with dynamics or phase-change records; see the Phase 25A and Phase 25B sections) is supported;
there is no historical migration chain. See [COMPATIBILITY_POLICY.md](COMPATIBILITY_POLICY.md).

## Manifest

A project is a user-selected directory containing a UTF-8 `manifest`:

```text
LAB 20
NEXT 1
END
```

Records between NEXT and END are deterministic ordered explicit fields. Stable
IDs are unsigned 64-bit decimal values; zero denotes absence only where the domain
permits it. NEXT preserves the never-reuse high-water mark. Strings use quoted
UTF-8 with project tokenizer escaping; numbers use locale-independent decimal
binary64 round-trip precision. Physical quantities use SI. Nonfinite values,
truncated/trailing records, duplicate identities, invalid references and invalid
model parameters are rejected before replacing the live project.

One document version replaces the old document/operation/container triple.
Individual model versions remain in their typed records because they identify
scientific semantics. No C structs, pointers or native-endian arrays are serialized.

| Records | Definition and explicit reader/writer |
| --- | --- |
| ENTITY, TRANSFORM, BOX, DISPLAY, GRAPH, NODE, PORT, CONNECT | `src/core/persistence.c` |
| PARAM, FEATURE, ELEMENT, CONSTRAINT | `src/cad/persistence.c` |
| MATERIAL, PAIR, MATERIAL_LINK, BODY, COLLIDER, JOINT, ACTUATOR, SIMULATION | `src/mechanics/persistence.c` |
| ENET, DEVICE, TERMINAL, SYMBOL, EWIRE, CONTROLLER, PIN, SIGNAL, LOGIC, SENSOR, ELECTRICAL | `src/electrical/persistence.c` |
| THERMAL_* | `tools/generate_thermal_records.py` |
| STRUCTURAL_* | `tools/generate_structural_records.py` |
| FLUID_* | `tools/generate_fluid_records.py` |
| THERMAL_FEM_* | `tools/generate_thermal_fem_records.py` |
| VERIFICATION_STUDY | `tools/generate_verification_records.py` |

The typed catalogs are the authoritative field order, type and SI descriptions;
`record_codegen.py` emits strict readers, writers and the canonical API metadata.
All current fields are required on disk, including element order/preconditioner,
local-refinement settings, strong-coupling controls and 3D/advection controls.
A 2D fluid study explicitly stores `nz=0`; this remains a supported physical model.
A collider record has exactly its defined fields; ignored trailing values are invalid.

Persistent geometry is CAD definition, not display/collision/FEM/CFD meshes.
Semantic structural and thermal boundary references are stored as stable feature,
region/element roles or explicit construction-plane/point selections. Numerical
settings persist; hardware device identities and provider secrets do not.

Save holds the project writer lock, writes a private temporary file, syncs it,
renames it, then syncs the directory. Load builds and validates a separate project
before publication. Failed load preserves live project/history. The serialized
current definition is also the canonical input to definition hashes.

## Immutable results

| Container | Current encoding |
| --- | --- |
| Simulation experiment | `LAB_EXPERIMENT 6` metadata; `LABTS001` time series |
| Structural static/modal | `LAB_FEM_RESULT 7`; `LABFEM06` binary fields |
| CFD | `LAB_CFD_RESULT 3`; `LABCFD03` binary fields |
| Spatial thermal FEM | current thermal field payload in `src/numerics/evidence_storage.c` |
| NumericalEvidence | current evidence payload in `src/numerics/evidence_storage.c` |
| Compute provenance | `LABCMP01`, required for current FEM/CFD/thermal/evidence archives |
| Measured backend equivalence | optional `equivalence.bin`; absence means no comparison measured |

Every frozen definition must use the current project format (LAB 20 or LAB 21). FEM/CFD payload versions retain their
current layout, but old decoders and missing-provenance fallback are deleted.
Binary data uses explicit little-endian uint64 words and IEEE-754 binary64, with
size/count bounds, finite-value validation, checksums and definition/grid/mesh
identity validation. `src/core/binary_stream.h` owns the shared checked word/real
encoding; domain readers own payload interpretation and allocation. No raw struct
packing or host alignment dependence is allowed.

FEM stores independent nodes/connectivity/provenance, displacements, reactions,
raw stress/strain, integration-point data, modal fields and diagnostics. Recovered
visual stresses do not replace raw values. CFD stores grid identity and staggered
pressure/velocity/temperature state, diagnostic history and numerical controls.
Solver/model/backend metadata records the actual computation.

Immutable publication creates a new output directory and writes its publication
marker only after required payloads. Incomplete unpublished directories are
errors, never successful results. Unsupported versions return a structured error;
current malformed payloads and stale identities remain distinct failures.

## Caches and API

Caches are disposable derived runtime data. Changed geometry/settings/element
order/scheme or implementation versions invalidate identity and regenerate. There
is no cache migration facility. GPU representations are owned by the study runtime
and invalidated with its numerical inputs.

Engineering API v2 is independent of the document version. It uses decimal-string
IDs, typed parameters, explicit permissions and schema discovery. Only canonical
current tool names are supported. See [AGENT_API.md](AGENT_API.md).

## Nonlinear records and results

Current records add `structural.plastic`, `structural.property`,
`structural.nonlinear`, `structural.path`, and `structural.contact` using the same
schema registry as Command Core/API v2. Study type 2 is NONLINEAR_STATIC. Format
9 is rejected; there is no migration reader. Current fixtures are written directly.

FEM publication format 4 uses `LABFEM03` for shared field data and requires `LABNL001` for a
nonlinear study. The latter stores explicit little-endian binary64/integer words,
raw integration-point state/stress/strain, attempted increments and work diagnostics.
Lengths, bounds, finite values and checksums are validated before publication.
Thermal field `LABHTF03` adds source study/revision, total plastic heat and explicit
pulse duration. A static mechanical load factor is never silently interpreted as time.

Advanced CFD definitions record flow model, SST initialization/floors/Pr_t, ideal-gas EOS/CFL and semantic fluid interfaces. CFD result 3 includes k/omega/eddy viscosity/distance or conserved gas fields and model diagnostics. Structural publication format 4 and thermal LABHTF03 require a current checksummed `LABXFR01` transfer-provenance sidecar, including an explicit empty record when no fluid source exists. There are no migration readers.

## LAB 13 (Phase 19)

One forward-only bump from LAB 12; no LAB 12 reader exists. New persistent fields: `structural.bc` and
`structural.load` `hx hy hz` (selector 4, an axis-aligned box centred at `px py pz`); load type 6 (a stated
resultant spread uniformly over the selected boundary measure: beam node, shell free-edge length, solid
facet area); `verification.study` `axis statistic percentile x0 y0 z0 x1 y1 z1` (structural metrics 7 strain
energy, 8 reaction, 9 region displacement, 10 region stress statistic). Numerical evidence was `LABVER04` in Phase 20 (history; the current container is `LABVER07`, below)
(per-level RAW stress record, tracked-mode and cluster record, study quantity, trimmed-level count and cluster window/completeness; `LABVER03` in Phase 19, forward-only). Structural
results are unchanged (`LABFEM`, format 6).

## Phase 23B physical shell offsets

Current structural publication is `LAB_FEM_RESULT 7` / `LABFEM06`, superseding the historical format 6 described above. The reduced element payload includes an explicit physical-midsurface-minus-reference-DOF offset vector per node. Reduced mesher version is 3; mesh/operator hashes include offsets. Submodel transfer revision 4 / `LABSUB04` invalidates pre-offset transfer evidence. Old result files require recomputation; no migration reader was added. Project definitions and Engineering API v2 are unchanged.

## LAB 14, LABNL003 and LABVER06 (Phase 23D)

One forward-only bump from LAB 13; no LAB 13 reader exists (the two checked-in manifests under `examples/` and
`tests/fixtures/` were rewritten). `structural.nonlinear` gains four persistent fields after
`displacement_tolerance`: `solver` (0 auto, 1 direct skyline LDLT with inertia, 2 iterative MINRES+IC(0)),
`stability_policy` (0 stop_at_critical, 1 continue_flagged), `critical_tolerance` (relative load-factor width of the
critical-point bracket; 0 selects 1e-3) and `direct_memory_mb` (direct factor budget; 0 selects 1024).

The nonlinear result payload is `LABNL003` (version 3), superseding `LABNL002`. After the former header words it
stores the solver used and requested, the stability policy, the termination (0 complete, 1 critical point), the
counters of unstable/unknown increments and inertia changes, the direct-factor size, the critical-point record
(segment, negative eigenvalues of both sides, probes, tolerance flags, ten binary64 values) and, per increment,
`stability`, `negative`, `quasi_null` and the smallest scaled pivot. Loading validates the combinations (a STABLE
increment has no negative or quasi-null pivot, an UNSTABLE one has at least one, no inertia means UNKNOWN, the
counters match the increments). A result that stopped at a critical point (`complete = false`) may be published;
any other incomplete result may not. `LABNL002` is rejected: recompute old nonlinear results.

The numerical-evidence container is `LABVER06`: each level appends `stability` (0 not applicable, 1 stable,
2 unstable, 3 unknown), `negative_eigenvalues`, `termination`, `critical_lower` and `critical_upper`. `LABVER05`
is rejected.

## LABVER07 (Phase 23E)

The numerical-evidence container is `LABVER07`: the refinement quantity of a study may be `STRESS_LINEARIZED` (4), the equivalent stress of a stress classification line at a fixed physical position. Nothing else changed.
`LABVER06` is not read (forward-only). Project (`LAB 14`) and nonlinear (`LABNL003`) formats are unchanged.

## LAB 15 and LABVER08 (Phase 23F)

One forward-only bump from LAB 14; no LAB 14 reader exists (the checked-in manifest under `tests/fixtures/` and the three `structural.study` records of `examples/*.labscript` were rewritten). `STRUCTURAL_STUDY` gains six fields after `idealization`:
`thin_layers` (0 off, 2..32: the graded thin-wall sweep mesh and its level), `thin_growth`, `thin_min`, `thin_max`, `thin_flat_axial`, `thin_flat_plane` (0 = the default recipe; see [FEM meshing](FEM_MESHING.md)). The mesher version is 4; Phase 23G made it 5 (the same fields, a different mesh: the quality rule of the near zones). A result stored by mesher 4 still loads.

The numerical-evidence container is `LABVER08`: each level appends `local_size` (the measured size of the elements around a fixed line, 0 when not measured) after `fit_residual`. `LABVER07` is rejected.
Result storage (`LABFEM06`) and the nonlinear payload (`LABNL003`) are unchanged; their readers accept meshes up to the sanity caps of `structural.h` (4,000,000 nodes, 16,000,000 tetrahedra) instead of 150,000 / 600,000.

## LAB 21 and LABDY001 (Phase 25B)

A project with transient dynamics records (`STRUCTURAL_DYNAMIC id study version steps function dt mass_damping
stiffness_damping duration period`) is written as LAB 21; every other project is still written as LAB 20, byte for byte as
before. Readers accept both. A type-4 result directory adds `dynamic.bin` (magic `LABDY001`, checksummed): the transient history.
See [STRUCTURAL_DYNAMICS.md](STRUCTURAL_DYNAMICS.md).

Phase change uses the same version: a project with `THERMAL_PHASE id material version solidus liquidus latent_heat` lines is
also written as LAB 21. A thermal FEM result with phase change adds `phase.bin` (magic `LABPH001`, checksummed): the liquid
fraction field, the latent energy, the molten volume and the Newton counts. See [THERMAL_PHASE_CHANGE.md](THERMAL_PHASE_CHANGE.md).

## LAB 20, LABNL005 and LABVER09 (Phase 25A)

One forward-only bump from LAB 19; no LAB 19 reader exists (the checked-in manifests under `tests/fixtures/` and `examples/` were rewritten: `shell_layers 0` was appended to every `STRUCTURAL_NONLINEAR` line and
three zero times to the task journal of the demo). Three changes ([PLASTICITY_SHELL.md](PLASTICITY_SHELL.md), [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md), [TASKS.md](TASKS.md)):

```text
STRUCTURAL_NONLINEAR ... arc_localization shell_layers        one field at the end (token 30): the layers through the thickness of a plastic shell, 0 = the default (11), otherwise 3 to 41 (an odd count is not
                                                              required: the rule is Gauss-Lobatto). With no plastic material in the study it changes nothing. Part of the model hash, like every solver setting

TASK_RUN ... proposal_index x 3 started_at finished_at decided_at "client" "session_provider" "session_model"       three times in seconds since the epoch (binary64 round trip), 0 = not recorded
TASK_ATTEMPT task index flags grid x 3 value x 3 has_objective objective mass_known mass at count "reason"      the time the attempt was recorded
```

* **Time in the history of the tasks.** The core stamps each event of the journal with the system clock when it writes it: the start of a run, each attempt, the end and the decision (accept or reject). An event is stamped
  with the **later of the clock and the latest stamp of its run**, so along a run the stamps never decrease, even when the clock steps back (equal stamps) and a clock that gives nothing usable leaves 0 ("not recorded"). A run
  closed at load as `INTERRUPTED` is stamped with the moment of the load. The loader refuses a manifest whose times are not finite or are negative, whose end precedes the start, whose decision precedes the end, or whose attempts fall outside
  `[started_at, finished_at]` (a zero is "not recorded" and is not compared). The API reports them as `{epoch_s, utc}` (`times.started`, `times.finished`, `times.decided`, `at` of an attempt). Times are metadata of the journal: they do not enter a hash, a snapshot or a draft.
  `lab_task_set_clock` replaces the clock (tests use a fixed one, so two runs of the same task write the same manifest).
* **`LABNL005`** supersedes `LABNL004` (rejected: recompute old nonlinear results). After the nine counters of the arc-length header: `shell_layers`, `plastic_corner_points`, `plastic_displacement_planes`; per increment the 28 words
  now include the dissipation, the yield ratio (largest equivalent stress over the current yield stress), the largest total strain of a surface layer and the transverse-shear ratio; and, when `shell_layers > 0`, the layer history of every
  element (`4 x layers` records of six words: plastic strain `ep[3]`, equivalent plastic strain, dissipation, plastic work) and the equivalent plastic strain of every element (the plastic field). The loader validates the exact size
  and that layers need a reduced (shell) result. The length is `8 + 8 (28 + 3 + 10 + 20 + points 22 + 2 nodes + increments 28 + 1 + 16 + 3 + 33 + 39 critical points + modes + 13 increments + layered history)`.
* **`LABVER09`** supersedes `LABVER08` (rejected: the result is listed as unreadable by the result store and recomputed). Each level appends `collapse_event` (0 none, 1 limit point, 2 bifurcation, 3 unclassified, 4 ductility),
  `collapse_flags` (1 lower bound, 2 stability unknown, 4 confirmed, 8 yielded, 16 stalled, 32 path complete), `collapse_reached`, `collapse_stable`, `collapse_yield` (the first-yield load factor), `collapse_kappa` (the largest plastic strain up to the event),
  `collapse_limit` (the allowable) and `collapse_balance` (the work balance). Structural **metric 12** is the collapse load factor of a nonlinear shell path with a plastic material.

## LAB 19 (Phase 24D)

One forward-only bump from LAB 18; no LAB 18 reader exists (the checked-in manifests under `tests/fixtures/` and `examples/` and the three `structural.study` lines of `examples/*.labscript` were rewritten).
Two changes ([RESULT_STORE.md](RESULT_STORE.md), [IDEALIZATION.md](IDEALIZATION.md)):

```text
STRUCTURAL_STUDY ... thin_flat_plane idealization_rule        one field at the end: why the idealization was chosen (0 none recorded, 1 user, 2 slender, 3 compact, 4 buckling). A label: it is not
                                                              an input of any result (the dependency of a study ignores it)

RESULTS next_id next_sequence                                 the index of the results of the project, after the task journal; written only when there is at least one
RESULT id kind study evidence variant dependency precise sequence mesher solver model bytes created "token"
```

* `RESULT` belongs to the **editor**, like the journal: it is written by `lab_save` and read by `lab_load` into the store of the editor, never enters a snapshot, a draft, a fork or a hash. `kind` 0 structural, 1
  verification (`evidence` is the verification study, `study` the study it measures), 2 heat FEM; `dependency` is the hash of [include/lab/dependency.h](../include/lab/dependency.h) at adoption; `precise` 1 when it is the closure
  of the study and 0 when it is the whole model; `created` is seconds since the epoch; `token` names the directory `results/<token>/` that holds the result. The loader checks the enumerations, a non-zero ID and
  dependency, a valid token, unique IDs and tokens, IDs below the counters, an evidence ID exactly for kind 1, and at most 512 entries; a manifest that fails any of it is refused whole. The payload is not read at load
  (see RESULT_STORE.md); a missing or corrupt directory is a state of the entry, not an error of the project.
* The result directories are in the formats that already existed (`LABFEM06`, `LABVER08`, `LABHTF03`: unchanged), each with the full project save of its frozen definition.
* UI-4 v0.1: the window's own solves (▶, the Study chapter) are adopted into this index too, so they are saved and found again on reopening ([RESULT_STORE.md](RESULT_STORE.md) §9).
  No format change: the manifest stays LAB 20 / LAB 21, COMPATIBILITY_POLICY.md is unchanged, and a project saved before simply lists no results of the window.

## LAB 18 (Phase 24C)

One forward-only bump from LAB 17; no LAB 17 reader exists (the checked-in manifests under `tests/fixtures/` and `examples/` were rewritten; the demo project of the arc-length example now carries a task and
its run). Two kinds of data about the Assistant's tasks, written differently ([TASKS.md](TASKS.md)):

```text
TASK id version sense target objective_variable engine variable_count requirement_count max_evaluations max_seconds
     (count safer parameter x 4 lo hi step) x 3   requirement x 8   "name"                                   a table of the project

TASK_RUN_DEFINITION  <the same fields as TASK: the frozen copy of the task the run executes>                    the journal of the editor
TASK_RUN task state reason end engine evaluations attempts points x 3 base_hash requirements_hash monotone_violated seconds
         base_mass_known base_mass has_proposal proposal_variant proposal_attempt proposal_index x 3 "client" "session_provider" "session_model"
TASK_RUN_TEXT task "summary" "note"
TASK_ATTEMPT task index flags (1 baseline, 2 admissible, 4 failed) grid x 3 value x 3 has_objective objective mass_known mass count "reason"
TASK_RESULT task index slot requirement quantity sense verdict why confidence flags (1 value, 2 band, 4 margin, 8 margin is a difference)
            value band limit margin margin_low verified_scope not_verified_scope "why_text"
```

* `TASK` is the template: a table of the project, in `draft.diff`, undo and redo (`LAB_SET_TASK`, `LAB_DELETE_TASK`) and the ID index (`LAB_ID_TASK`), **excluded from the model hash**. Validation: version, a name of 1 to 95 bytes (unique),
  one to three variables each driving one to four distinct parameters (no parameter in two variables) with a finite range `lo < hi`, `step > 0` and a whole number of steps (2 to 4096 grid points), one to eight distinct
  requirements, an objective that fits the sense, 1 to 256 evaluations, 0 to 86400 seconds; at most 16 tasks. References are checked when a task is set and when it runs, not by `lab_validate`.
* The **journal** (`TASK_RUN_DEFINITION`, `TASK_RUN`, `TASK_RUN_TEXT`, `TASK_ATTEMPT`, `TASK_RESULT`) belongs to the **editor**, not to the project: it is written by `lab_save` after the project records and read by `lab_load`
  into the editor, never enters a snapshot, a draft or a hash. Attempts have no ID (an attempt is `(task, index)`); a run is self-describing (its frozen definition, the hashes it was judged against). The loader checks every
  enumeration and count, that each run has all of its attempts and each attempt all of its results, and that no run or definition is left half read; a manifest that fails any of it is refused whole. The journal is bounded
  (64 runs, 2048 attempts, 257 per run, summaries and reasons clipped to the line limit) so that a saved project always loads. A run saved as `RUNNING` is closed at load: `CANCELLED`, reason `INTERRUPTED`.

## LAB 17 (Phase 24B)

One forward-only bump from LAB 16; no LAB 16 reader exists (the checked-in manifests under `tests/fixtures/` and `examples/` were rewritten; the first line is the only change for projects without
the new records). Two new record kinds, both about what the user wants rather than what the model is:

```text
REQUIREMENT id version quantity qualifier sense limit_source limit limit_material limit_property safety_factor target axis region x0 y0 z0 x1 y1 z1 count
            (study evidence) x 8   "unit" "name"
VARIANT id version "name" "note"
VARIANT_OVERRIDE id index parameter "expression"
```

* `REQUIREMENT` is one line: quantity 0 stress, 1 displacement, 2 buckling factor, 3 frequency, 4 maximum temperature, 5 mass; qualifier by quantity; sense 0 `at_most`, 1 `at_least`; `limit_source` 0 the
  stated `limit` (SI), 1 a material property (`limit_property` 1 = yield, `safety_factor` >= 1, `limit_material` = the structural material ID; `limit` is then ignored); `count` cases of the eight
  `(study, evidence)` pairs, always written, zero filled; the display unit of the limit and the name. Validation (`lab_validate`): known quantity, qualifier and sense, a finite stated limit above zero,
  a material source only for a stress limited by the yield with a safety factor of 1 to 1000, `count` of 1 to 8 (0 for a mass, which names its Part as `target`), distinct studies, an evidence that is not
  its own study, a unit of the family of the quantity, a name of 1 to 95 bytes; and when the record is set, that the studies, evidence, target and material exist. Whether an evidence
  is compatible with its study is judged when the requirement is evaluated (`EVIDENCE_INCOMPATIBLE`), not stored.
* `VARIANT` is the header line; its overrides follow as `VARIANT_OVERRIDE` lines in order of `index` (0 to 15) because sixteen expressions do not fit one line. Validation: parameters that exist and
  are unique within the variant, expressions under 127 bytes, at most 32 variants, unique names.
* The **model hash** (`lab_definition_hash`) no longer covers the `LAB` and `NEXT` lines, the `REQUIREMENT` and `VARIANT` records, nor the verification studies: none of them influences a solve, so
  editing a limit, adding a variant or a convergence study never makes a result stale. A verification result is made stale by its own verification record, compared when the evidence is read.
* The tables `requirements` and `variants` take part in `draft.diff`, in undo and redo (`LAB_SET_REQUIREMENT`, `LAB_DELETE_REQUIREMENT`, `LAB_SET_VARIANT`, `LAB_DELETE_VARIANT`,
  `LAB_PROMOTE_VARIANT`) and in the ID index (`LAB_ID_REQUIREMENT`, `LAB_ID_VARIANT`).

See [REQUIREMENTS.md](REQUIREMENTS.md) and [VARIANTS.md](VARIANTS.md).

## LAB 16 and LABNL004 (Phase 23H)

One forward-only bump from LAB 15; no LAB 15 reader exists (the checked-in manifest under `tests/fixtures/` and the `structural.nonlinear` record of
`examples/nonlinear-bar.labscript` were rewritten). `structural.nonlinear` gains fourteen fields after `direct_memory_mb`, all zero = the historical behaviour:
`control` (0 `structural.path`, 1 `arc_length`), `arc_initial`, `arc_minimum`, `arc_maximum` (dimensionless arc length; 0 selects 0.05, 1e-6, 0.25), `arc_iterations` (0 selects 5),
`arc_load_scale`, `arc_lambda_target`, `arc_max_displacement` (m), `arc_max_steps`, `arc_max_path`, `arc_allow_negative`, `arc_max_critical`, `arc_branch_switch` (0 no, 1 `+phi`, 2 `-phi`, 3 both)
and `arc_localization` (0 selects 1e-5). With `control = 0` every `arc_*` field must be zero. With `control = 1` the study must be a nonlinear shell study with `solver != iterative`, without
`structural.path` records, and at least one of `arc_lambda_target`, `arc_max_displacement`, `arc_max_steps`, `arc_max_path` must be set.

The nonlinear result payload is `LABNL004` (version 4), superseding `LABNL003`. Appended to the former content: the arc-length header (control, complete, the numbers of critical points, stored modes, mode size,
the branch count and the final branch, nine counters), the load scale, total arc length and target error, three branch records (status, attempts, expected and observed negative eigenvalues, points, termination, `xi`,
distance, amplitude, starting load factor, arc length), the critical points (kind, inertia on both sides, probes, flags, bracket in arc length and load factor, eigenvalues and `rho` at both ends, the tangent
components, the cubic Hermite estimates, the second-order coefficient, growth), the stored critical modes (`6 x nodes` values each) and, per increment, `branch`, the rejection reason, the signs of the determinant and of the
bordered determinant and nine real diagnostics (arc length, arc step, `d lambda / d s`, Schur denominator, jump, tangent cosine, growth, constraint and bordered residual). Loading validates the exact size, the combinations (an arc result has
a direct solver, `final_branch < branch_count`, every stored mode belongs to a critical point and has `6 x nodes` values, a result under path control carries no arc data) and the checksum. An arc-length result that ended in `ARC_STEP_TOO_SMALL`,
`ARC_NO_CONVERGENCE` or `ARC_CAPACITY` (`complete = false`) may be published like one that stopped at a critical point; any other incomplete result may not. `LABNL003` is rejected: recompute old nonlinear results.

The numerical-evidence container is unchanged (`LABVER08`): a `kind = 4` study of an arc-length study refines `arc_initial = arc_maximum`, and structural metric 11 is the load factor of critical point number `axis` (0 to 3).

The `termination` word of each level of `LABVER08` now carries the full code of `LabNonlinearTermination` (0 complete, 1 critical point, 5 to 10 the requested arc-length stops, 11 to 13 a partial arc-length path; 2 to 4 and anything above 13 are rejected on loading). It was 0 or 1 before; the container version is unchanged because no older file can contain another value.
