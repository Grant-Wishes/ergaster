#include "lab/platform.h"
#include "agent_internal.h"
#include "lab/cad.h"
#include "lab/electrical.h"
#include "lab/model_card.h"
#include "lab/nonlinear.h"
#include "lab/thermal.h"
#include "lab/variant.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

typedef struct {const char *name,*description,*schema;unsigned permission;bool mutates;} Tool;
#define OBJ "{\"type\":\"object\",\"additionalProperties\":false,\"properties\":{"
#define END "}}"
#define ID "{\"type\":\"string\",\"pattern\":\"^(0|[1-9][0-9]{0,19})$\"}"
#define NUM "{\"type\":\"number\"}"
#define VEC3 "{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3}"
#define STR "{\"type\":\"string\",\"maxLength\":1023}"
#define PAGE OBJ "\"offset\":{\"type\":\"integer\",\"minimum\":0},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":64},\"part\":" ID ",\"type\":{\"type\":\"integer\"},\"prefix\":" STR END
#define EMPTY OBJ END
#define EVALUATE OBJ "\"id\":" ID ",\"variant\":" ID ",\"offset\":{\"type\":\"integer\",\"minimum\":0},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":32}" END
#define COMPUTE "{\"type\":\"string\",\"enum\":[\"cpu\",\"cuda\",\"auto\"]}"
#define SOLVE_ID OBJ "\"id\":" ID ",\"compute\":" COMPUTE "},\"required\":[\"id\"]}"
#define ONE_ID OBJ "\"id\":" ID "},\"required\":[\"id\"]}"
#define STEPS OBJ "\"steps\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100000}" END
static const Tool tools[]={
 {"compute.inspect","Discover optional execution backends and FP64 capabilities",EMPTY,LAB_AGENT_READ,false},
 {"compute.backend.set","Set session execution preference; no persistent edit or device IDs",OBJ "\"compute\":" COMPUTE "},\"required\":[\"compute\"]}",LAB_AGENT_SIMULATE,false},
 {"verification.result.inspect","Inspect evidence result with model warnings per refinement level",ONE_ID,LAB_AGENT_READ,false},
 {"verification.refine_mesh","Halve/ratio-refine a persistent mesh-verification definition through Command Core",ONE_ID,LAB_AGENT_EDIT,true},
 {"verification.refine_timestep","Refine a persistent time/coupling verification definition through Command Core",ONE_ID,LAB_AGENT_EDIT,true},
 {"verification.result.store","Store immutable numerical evidence beneath authorized project directory",ONE_ID,LAB_AGENT_SAVE,false},
 {"thermal_fem.result.store","Store spatial thermal field beneath authorized project directory",ONE_ID,LAB_AGENT_SAVE,false},
 {"verification.study.run","Run bounded isolated refinements; returns numerical evidence, not physical certification; optional variant solves the materialized variant (0: baseline); optional cooperative timeout_s",OBJ "\"id\":" ID ",\"compute\":" COMPUTE ",\"variant\":" ID ",\"timeout_s\":{\"type\":\"number\",\"minimum\":1,\"maximum\":86400}},\"required\":[\"id\"]}",LAB_AGENT_EXPERIMENT,false},
 {"verification.result.compare","Compare evidence; explicitly distinguishes design and resolution",OBJ "\"a\":" ID ",\"b\":" ID END,LAB_AGENT_READ,false},
 {"thermal_fem.solve","Solve spatial steady/transient heat conduction on a dedicated FEM mesh",SOLVE_ID,LAB_AGENT_EXPERIMENT,false},
 {"thermal_fem.result.list","List frozen spatial temperature fields",EMPTY,LAB_AGENT_READ,false},
 {"thermal_fem.result.summary","Temperature, energy, convergence and validity evidence",ONE_ID,LAB_AGENT_READ,false},
 {"thermal_fem.result.probe","Probe a zero-based FEM temperature node",OBJ "\"id\":" ID ",\"node\":" NUM END,LAB_AGENT_READ,false},
 {"structural.convergence","Evaluate numerical evidence from immutable structural mesh-refinement results; excludes design changes",OBJ "\"ids\":{\"type\":\"array\",\"maxItems\":16,\"items\":" ID "},\"threshold\":" NUM END,LAB_AGENT_READ,false},
 {"verification.suggest","Deterministic applicable checks; recommendations are not validation",OBJ "\"domain\":{\"type\":\"string\",\"enum\":[\"structural\",\"thermal\",\"electrical\",\"mechanics\",\"fluid\",\"cfd\",\"coupling\"]}" END,LAB_AGENT_READ,false},
 {"fluid.network.solve","Solve frozen hydraulic network with pressure/flow/energy diagnostics",EMPTY,LAB_AGENT_SIMULATE,false},
 {"fluid.network.inspect","Inspect fluid graph physical port semantics and counts",EMPTY,LAB_AGENT_READ,false},
 {"fluid.cfd.run","Run bounded CFD transient or continue a matching frozen snapshot",OBJ "\"id\":" ID ",\"initial_result\":" ID ",\"steps\":" NUM ",\"thermal_experiment\":" ID ",\"compute\":" COMPUTE END,LAB_AGENT_EXPERIMENT,false},
 {"fluid.interface.preview","Conservative planar CAD surface load map from immutable CFD result",OBJ "\"id\":" ID ",\"interface\":" ID ",\"compute\":" COMPUTE END,LAB_AGENT_SIMULATE,false},
 {"fluid.interface.transfer","Map CFD wall load and solve target linear structural or thermal FEM study",OBJ "\"id\":" ID ",\"interface\":" ID ",\"compute\":" COMPUTE END,LAB_AGENT_EXPERIMENT,false},
 {"fluid.result.list","List immutable CFD snapshots",EMPTY,LAB_AGENT_READ,false},
 {"fluid.result.summary","CFD SI diagnostics, version, warnings and stale status",ONE_ID,LAB_AGENT_READ,false},
 {"fluid.result.wall_thermal","Solved wall flux and effective h/Nu with explicit reference temperature, length and speed",OBJ "\"id\":" ID ",\"face\":" NUM ",\"reference_temperature_K\":" NUM ",\"reference_length_m\":" NUM ",\"reference_speed_m_s\":" NUM END,LAB_AGENT_READ,false},
 {"fluid.result.probe","Probe zero-based cell with raw pressure/temperature and face-averaged velocity",OBJ "\"id\":" ID ",\"i\":" NUM ",\"j\":" NUM ",\"k\":" NUM END,LAB_AGENT_READ,false},
 {"fluid.result.compare","Compare two immutable CFD snapshots",OBJ "\"a\":" ID ",\"b\":" ID END,LAB_AGENT_READ,false},
 {"fluid.result.store","Store CFD result under authorized project directory",ONE_ID,LAB_AGENT_SAVE,false},
 {"fluid.delete","Delete fluid definition; reject surviving references",ONE_ID,LAB_AGENT_EDIT,true},
 {"structural.solve","Run immutable linear/modal/nonlinear study; optional lumped or spatial temperature snapshot; optional variant solves the materialized variant instead of the baseline; optional cooperative timeout_s (clean CANCELLED, host survives)",OBJ "\"id\":" ID ",\"thermal_experiment\":" ID ",\"thermal_fem_result\":" ID ",\"compute\":" COMPUTE ",\"variant\":" ID ",\"timeout_s\":{\"type\":\"number\",\"minimum\":1,\"maximum\":86400},\"memory_budget_mb\":" NUM END,LAB_AGENT_EXPERIMENT,false},
 {"structural.submodel.evidence","NumericalEvidence linking fixed parent and locally refined T10 results; metric 0 regional stress mean 1 energy 2 cut force 3 linearized lo-to-hi path (Phase 22: six-component bending, Simpson) 4 SCL membrane+bending equivalent stress of the fixed line lo-to-hi 5 SCL membrane equivalent stress (axial points away from the discontinuity)",OBJ "\"ids\":{\"type\":\"array\",\"maxItems\":16,\"items\":" ID "},\"lo\":" VEC3 ",\"hi\":" VEC3 ",\"axial\":" VEC3 ",\"metric\":" NUM ",\"tolerance\":" NUM END,LAB_AGENT_READ,false},
 {"structural.submodel.scl.series","Up to 64 stress classification lines (nine numbers each: start, end, axial) evaluated on every refined local result in one call: per line the SCL quantities of each level (with the nodal-force variant `nodal` where the line lies on a conforming mesh plane) and the NumericalEvidence of the membrane+bending and the membrane series; the transfer evidence of the finest level",OBJ "\"ids\":{\"type\":\"array\",\"maxItems\":16,\"items\":" ID "},\"lines\":{\"type\":\"array\",\"maxItems\":576,\"items\":" NUM "},\"tolerance\":" NUM ",\"nodal_half_width\":" NUM END,LAB_AGENT_READ,false},
 {"structural.stress.scl","Stress classification line through a wall thickness of a solid result: membrane (six components), in-plane bending, von Mises of membrane and membrane+bending on both faces, peak (reported only); exact piecewise integration or Simpson with explicit samples",OBJ "\"id\":" ID ",\"start\":" VEC3 ",\"end\":" VEC3 ",\"axial\":" VEC3 ",\"samples\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":4096}" END,LAB_AGENT_READ,false},
 {"structural.stress.section","Resultant of the stress over a complete cross-section plane x_axis = position of a solid result (force and moment about an origin, exact for the affine element stress); equals the external load on the part beyond the plane",OBJ "\"id\":" ID ",\"position\":" NUM ",\"axis\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":2},\"origin\":" VEC3 END,LAB_AGENT_READ,false},
 {"structural.stress.plane","Phase 23G: traction resultant of a complete mesh plane x_axis = position of a solid T10 result from the nodal forces of the elements on its + side, against the same quantity from the nodes beyond (reaction + force): equal to round-off; also the split into applied loads and reactions beyond the plane",OBJ "\"id\":" ID ",\"position\":" NUM ",\"axis\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":2},\"origin\":" VEC3 END,LAB_AGENT_READ,false},
 {"structural.mesh.quality","Phase 23G: scaled Jacobian of the tetrahedra of a solid result against stress classification lines (six numbers each: start, end): the minimum overall and among the tetrahedra within radius of a line, and the number below the near and far thresholds",OBJ "\"id\":" ID ",\"lines\":{\"type\":\"array\",\"maxItems\":24576,\"items\":" NUM "},\"radius\":" NUM ",\"near_threshold\":" NUM ",\"far_threshold\":" NUM END,LAB_AGENT_READ,false},
 {"structural.stress.linearize","Membrane plus bending tensors over an explicit solid path; raw peak retained",OBJ "\"id\":" ID ",\"start\":" VEC3 ",\"end\":" VEC3 ",\"intervals\":" NUM END,LAB_AGENT_READ,false},
 {"structural.submodel.solve","Solve local T10 span driven by immutable global Beam/Shell result; AUTO backend",OBJ "\"id\":" ID ",\"global\":" ID ",\"compute\":" COMPUTE ",\"timeout_s\":" NUM ",\"memory_budget_mb\":" NUM END,LAB_AGENT_EXPERIMENT,false},
 {"structural.submodel.result.inspect","Inspect transfer provenance, stale-parent status and interface equilibrium",ONE_ID,LAB_AGENT_READ,false},
 {"structural.boundary.reactions","Paged reaction distribution on an explicit support region",OBJ "\"id\":" ID ",\"boundary\":" ID ",\"offset\":" NUM ",\"limit\":" NUM END,LAB_AGENT_READ,false},
 {"structural.boundary.resultants","Inspect explicit load/support resultants, reactions and conservation",OBJ "\"id\":" ID ",\"boundary\":" ID END,LAB_AGENT_READ,false},
 {"structural.result.zones","Global/local stress scope and explicit boundary mode participation",ONE_ID,LAB_AGENT_READ,false},
 {"structural.section.properties","Evaluate current CAD-linked section area, centroid, inertia, torsion and shear areas",ONE_ID,LAB_AGENT_READ,false},
 {"structural.mesh.inspect","Generate/reuse independent FEM mesh and inspect quality",ONE_ID,LAB_AGENT_SIMULATE,false},
 {"structural.result.nonlinear","Accepted nonlinear history, convergence evidence, solver used and stability evidence (inertia of the reduced tangent, critical-point bracket, termination); a layered J2 shell adds `plasticity`: layers, dissipation, diagnostics and the collapse summary (first yield, first event, collapse load factor or lower bound, energy balance)",ONE_ID,LAB_AGENT_READ,false},
 {"structural.curve","Paginated load/displacement/reaction, plastic-work, dissipation and yield-ratio path with per-increment negative eigenvalues and stability class; arc-length results add the branch, arc length, dlambda/ds, determinant sign and the per-step evidence",OBJ "\"id\":" ID ",\"offset\":" NUM ",\"limit\":" NUM END,LAB_AGENT_READ,false},
 {"structural.result.dynamic","Phase 25B: the time history of a transient dynamics result (study type 4), paged by step: load factor, largest nodal displacement, kinetic and strain energy, external work and damping dissipation",OBJ "\"id\":" ID ",\"offset\":" NUM ",\"limit\":" NUM END,LAB_AGENT_READ,false},
 {"structural.result.plastic","Phase 25A: the plastic zones of a layered J2 shell result, paged by element: the largest equivalent plastic strain through the thickness of each element and its centroid",OBJ "\"id\":" ID ",\"offset\":" NUM ",\"limit\":" NUM END,LAB_AGENT_READ,false},
 {"structural.result.critical_mode","Phase 23H: stored critical mode (eigenvector of the reduced tangent, unit norm in the scaled metric) of an arc-length critical point, paged by node (6 values each)",OBJ "\"id\":" ID ",\"index\":" NUM ",\"offset\":" NUM ",\"limit\":" NUM END,LAB_AGENT_READ,false},
 {"structural.result.contact","Nodal frictionless contact gap and pressure",OBJ "\"id\":" ID ",\"node\":" NUM END,LAB_AGENT_READ,false},
 {"structural.result.list","Immutable session structural results",EMPTY,LAB_AGENT_READ,false},
 {"structural.result.summary","Structural result SI metrics, warnings and revision",ONE_ID,LAB_AGENT_READ,false},
 {"structural.result.probe","Raw element or node result; zero-based local index; optional separate RECOVERED shell corner stress",OBJ "\"id\":" ID ",\"node\":" NUM ",\"element\":" NUM ",\"recovered\":{\"type\":\"boolean\"}" END,LAB_AGENT_READ,false},
 {"structural.mode.list","Frequencies Hz and normalized mode metadata",ONE_ID,LAB_AGENT_READ,false},
 {"structural.result.compare","Compare immutable structural scalar metrics",OBJ "\"a\":" ID ",\"b\":" ID END,LAB_AGENT_READ,false},
 {"structural.result.region","RAW stress statistics, recovered-error indicator and mass-weighted displacement over an explicit SI box; the global raw peak is always reported separately",OBJ "\"id\":" ID ",\"lo\":" VEC3 ",\"hi\":" VEC3 ",\"axis\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":3},\"statistic\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":3},\"percentile\":{\"type\":\"number\",\"minimum\":50,\"maximum\":100}},\"required\":[\"id\",\"lo\",\"hi\"]}",LAB_AGENT_READ,false},
 {"structural.fidelity.compare","Classified Beam/Shell/T10 comparison of one design revision: equivalence preconditions first, then end-section, energy, free-field stress, frequency and buckling differences; optional beam_modal/shell_modal results pair modes by shape; I and channel sections add an analytic Vlasov explanation of Beam limitations",OBJ "\"beam\":" ID ",\"shell\":" ID ",\"solid\":" ID ",\"beam_modal\":" ID ",\"shell_modal\":" ID ",\"axis\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":2},\"stress_axis\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":2},\"section_lo\":" VEC3 ",\"section_hi\":" VEC3 ",\"stress_lo\":" VEC3 ",\"stress_hi\":" VEC3 "},\"required\":[\"section_lo\",\"section_hi\",\"stress_lo\",\"stress_hi\"]}",LAB_AGENT_READ,false},
 {"structural.result.store","Store result beneath authorized project directory",ONE_ID,LAB_AGENT_SAVE,false},
 {"structural.delete","Delete structural definition; reject surviving references",ONE_ID,LAB_AGENT_EDIT,true},

 {"thermal.inspect","Evaluated capacities and temperatures, paged; current simulation or initial candidate",OBJ "\"offset\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":4096},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":64}" END,LAB_AGENT_READ,false},
 {"thermal.delete","Delete thermal definition; reject surviving references",ONE_ID,LAB_AGENT_EDIT,true},
 {"project.inspect","Compact project counts, revision and SI conventions",EMPTY,LAB_AGENT_READ,false},
 {"project.unsaved","One contract for 'something changed since the last save': the model (revision), the task journal and the results of the project; the serial that grows with every change and the one of the last save or load. A control call",EMPTY,LAB_AGENT_READ,false},
 {"structural.idealization.assess","What the rule of the core says about a Part for a kind of question (static, modal, nonlinear, buckling): beam above 8 times length over cross-section, beam for a linear buckling question, otherwise solid; the numbers and the sentence. Override it per study with structural.study.set",OBJ "\"part\":" ID ",\"question\":{\"type\":\"string\",\"enum\":[\"static\",\"modal\",\"nonlinear\",\"buckling\"]}},\"required\":[\"part\"]}",LAB_AGENT_READ,false},
 {"structural.study.assumptions","The rows a person reads before trusting a verdict, generated from the records of a study: material, supports, loads, the idealization (kind, the rule that chose it, a warning when it is outside its range), mesh and solver, convergence evidence",ONE_ID,LAB_AGENT_READ,false},
 {"host.resources","What the host holds and may hold: sessions used and allowed for its life, experiments per session, the memory the results of the sessions and of the project occupy against the budget, and the space the project results take on disk. A control call",EMPTY,LAB_AGENT_READ,false},
 {"result.unload","Free the memory of the stored results that are on disk (they are loaded again when a verdict needs them); the results themselves stay",EMPTY,LAB_AGENT_EDIT,false},
 {"result.list","The results the project keeps (structural, verification, heat FEM): for each whether it is current (for the baseline and for which variants) or not and why, superseded, loaded, on disk, unreadable, its bytes",OBJ "\"kind\":{\"type\":\"string\",\"enum\":[\"structural\",\"verification\",\"thermal_fem\"]},\"study\":" ID ",\"only_current\":{\"type\":\"boolean\"},\"offset\":{\"type\":\"integer\",\"minimum\":0},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":32}" END,LAB_AGENT_READ,false},
 {"result.inspect","One stored result: validity, dependency, producer, bytes, state",ONE_ID,LAB_AGENT_READ,false},
 {"result.usage","What the results of the project occupy: entries and bytes by kind, not current, superseded, pending deletion, unsaved in memory, free space of the volume, and the retention policy",EMPTY,LAB_AGENT_READ,false},
 {"result.delete","Delete a stored result: hidden from every lookup at once, its files removed when the project is saved, restorable with result.restore until then. The only way a result leaves the project",ONE_ID,LAB_AGENT_EDIT,false},
 {"result.restore","Undo result.delete before the project is saved",ONE_ID,LAB_AGENT_EDIT,false},
 {"result.keep","Keep a result of THIS session in the project (a copy) when it is current for the baseline or a variant; draft.commit does it for every current result of the session",OBJ "\"kind\":{\"type\":\"string\",\"enum\":[\"structural\",\"verification\",\"thermal_fem\"]},\"id\":" ID "},\"required\":[\"kind\",\"id\"]}",LAB_AGENT_EDIT,false},
 {"scene.inspect","Deterministic scene records",PAGE,LAB_AGENT_READ,false},
 {"part.list","Scene Parts",PAGE,LAB_AGENT_READ,false},
 {"part.inspect","Part geometry measurements and definition",ONE_ID,LAB_AGENT_READ,false},
 {"mechanics.inspect","Mechanics graph counts",EMPTY,LAB_AGENT_READ,false},
 {"electrical.inspect","Electrical graph counts",EMPTY,LAB_AGENT_READ,false},
 {"controller.io","Controller pin definitions",ONE_ID,LAB_AGENT_READ,false},
 {"model_cards.list","Equations, assumptions, validity and validation",EMPTY,LAB_AGENT_READ,false},
 {"warnings.list","CAD evaluation and active run model warnings",EMPTY,LAB_AGENT_READ,false},
 {"device.parameter","Edit a named electrical parameter through Command Core",OBJ "\"id\":" ID ",\"name\":" STR ",\"value\":" NUM END,LAB_AGENT_EDIT,true},
 {"part.create","Create parametric Part",OBJ "\"name\":" STR END,LAB_AGENT_EDIT,true},
 {"material.library.list","Phase 25B: built-in library of engineering materials and fluids (key, name, class, basis of the values, standard); paged, optional class filter",OBJ "\"offset\":{\"type\":\"integer\",\"minimum\":0},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":64},\"class\":{\"type\":\"string\",\"enum\":[\"metal\",\"polymer\",\"mineral\",\"fluid\"]}" END,LAB_AGENT_READ,false},
 {"material.library.describe","Every value of one library entry in SI, with its standard, basis (minimum, typical, indicative), source, notes, validity range and temperature factors",OBJ "\"key\":" STR "},\"required\":[\"key\"]}",LAB_AGENT_READ,false},
 {"material.library.apply","Create the records of a library entry in the draft, in one transaction: material, structural material, J2 data for ductile metals, temperature tables, thermal material (a fluid medium for fluids); returns their IDs",OBJ "\"key\":" STR "},\"required\":[\"key\"]}",LAB_AGENT_EDIT,true},
 {"entity.rename","Rename stable entity",OBJ "\"id\":" ID ",\"name\":" STR END,LAB_AGENT_EDIT,true},
 {"solve.start","Start a solve in a worker thread (structural, verification or thermal_fem; optional variant): returns a job at once. The result joins the session's results when it ends and is published by solve.status or the next tick; the job reserves an experiment while it runs and gives it back if it fails or is cancelled",OBJ "\"kind\":{\"type\":\"string\",\"enum\":[\"structural\",\"verification\",\"thermal_fem\"]},\"id\":" ID ",\"compute\":" COMPUTE ",\"variant\":" ID ",\"timeout_s\":{\"type\":\"number\",\"minimum\":1,\"maximum\":86400},\"memory_budget_mb\":" NUM "},\"required\":[\"kind\",\"id\"]}",LAB_AGENT_EXPERIMENT,false},
 {"solve.status","State, stage and progress of one job (or of all the session's jobs); a finished result is published into the session; stale is decided against the definition at the moment of the call. A control call: it answers after the session was cancelled or ended",OBJ "\"job\":" ID END,LAB_AGENT_READ,false},
 {"solve.cancel","Cancel a job cooperatively (the latency is the time to its next poll point); a cancelled job publishes nothing. A control call",OBJ "\"job\":" ID "},\"required\":[\"job\"]}",0,false},
 {"draft.save_as_variant","Turn the parameter changes of the draft into a named variant and put the baseline values back, in one transaction: the candidate becomes 'add this variant' (draft.commit publishes the variant and leaves the baseline alone). Refused, the draft untouched, when the draft changes anything but parameter expressions",OBJ "\"name\":" STR ",\"note\":" STR "},\"required\":[\"name\"]}",LAB_AGENT_EDIT,true},
 {"requirement.delete","Delete a requirement; an undoable edit of the draft",ONE_ID,LAB_AGENT_EDIT,true},
 {"requirement.parse_limit","Parse a limit with its unit (\"184 MPa\", \"75 C\") into SI for a quantity; a unit of another quantity is refused",OBJ "\"quantity\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":5},\"text\":" STR "},\"required\":[\"quantity\",\"text\"]}",LAB_AGENT_READ,false},
 {"requirement.evaluate","Verdict (MEETS, FAILS, UNDETERMINED, NOT_EVALUATED), margin with its band, confidence with its explanation and scope of requirements, judged from the results this session holds against the definition it sees or a variant; solves nothing",EVALUATE,LAB_AGENT_READ,false},
 {"requirement.attention","What needs attention: the failing requirements then the undetermined ones, worst first; the not evaluated ones listed apart",EVALUATE,LAB_AGENT_READ,false},
 {"variant.delete","Delete a variant; an undoable edit of the draft",ONE_ID,LAB_AGENT_EDIT,true},
 {"variant.promote","Make a variant the baseline in one undoable edit; the former baseline is kept as a variant unless keep_previous is false",OBJ "\"id\":" ID ",\"keep_previous\":{\"type\":\"boolean\"}},\"required\":[\"id\"]}",LAB_AGENT_EDIT,true},
 {"variant.compare","Baseline and variants side by side: per requirement the verdict, value, margin and confidence of each, the mass and the parameters that differ; read only, a cell without a result says missing",OBJ "\"variants\":{\"type\":\"array\",\"items\":" ID ",\"maxItems\":8},\"id\":" ID END,LAB_AGENT_READ,false},
 {"entity.reparent","Change hierarchy with cycle validation",OBJ "\"id\":" ID ",\"parent\":" ID END,LAB_AGENT_EDIT,true},
 {"entity.transform","Set SI position, Euler radians, dimensionless scale",OBJ "\"id\":" ID ",\"position\":{\"type\":\"array\",\"minItems\":3,\"maxItems\":3,\"items\":" NUM "},\"rotation\":{\"type\":\"array\",\"minItems\":3,\"maxItems\":3,\"items\":" NUM "},\"scale\":{\"type\":\"array\",\"minItems\":3,\"maxItems\":3,\"items\":" NUM "}" END,LAB_AGENT_EDIT,true},
 {"entity.delete","Delete entity; reject surviving references",ONE_ID,LAB_AGENT_EDIT,true},
 {"feature.delete","Delete feature; reject dependents",ONE_ID,LAB_AGENT_EDIT,true},
 {"joint.delete","Delete joint; validate references",ONE_ID,LAB_AGENT_EDIT,true},
 {"device.delete","Delete electrical record with reference validation",ONE_ID,LAB_AGENT_EDIT,true},
 {"draft.create","Independent candidate from current live revision; one per session, refused once the session is finished",EMPTY,LAB_AGENT_EDIT,false},
 {"draft.inspect","Candidate state and base revision",EMPTY,LAB_AGENT_READ,false},
 {"draft.diff","Structured old/new record changes",PAGE,LAB_AGENT_READ,false},
 {"draft.commit","Publish candidate as one undoable edit; the session becomes APPLIED, final",EMPTY,LAB_AGENT_EDIT,false},
 {"draft.discard","Discard candidate without changing live project; the session becomes REJECTED, final",EMPTY,LAB_AGENT_EDIT,false},
 {"transaction.begin","Begin atomic candidate transaction",EMPTY,LAB_AGENT_EDIT,false},
 {"transaction.validate","Validate candidate invariants",EMPTY,LAB_AGENT_READ,false},
 {"transaction.commit","Commit candidate transaction",EMPTY,LAB_AGENT_EDIT,false},
 {"transaction.rollback","Rollback candidate transaction",EMPTY,LAB_AGENT_EDIT,false},
 {"project.undo","Undo live coherent change; requires expected_revision",EMPTY,LAB_AGENT_EDIT,false},
 {"project.redo","Redo live coherent change; requires expected_revision",EMPTY,LAB_AGENT_EDIT,false},
 {"project.save","Save live project only to host-authorized directory",EMPTY,LAB_AGENT_SAVE,false},
 {"simulation.create","Create frozen simulation from candidate or live project",EMPTY,LAB_AGENT_SIMULATE,false},
 {"simulation.status","Runtime diagnostics; separate from project history",EMPTY,LAB_AGENT_READ,false},
 {"simulation.reset","Reset runtime initial state",EMPTY,LAB_AGENT_SIMULATE,false},
 {"simulation.run","Schedule bounded fixed steps",STEPS,LAB_AGENT_SIMULATE,false},
 {"simulation.pause","Stop scheduled stepping",EMPTY,LAB_AGENT_RUNTIME,false},
 {"runtime.apply_impulse","Record runtime impulse at COM",OBJ "\"id\":" ID ",\"x\":" NUM ",\"y\":" NUM ",\"z\":" NUM END,LAB_AGENT_RUNTIME,false},
 {"runtime.set_actuator_target","Record runtime actuator target",OBJ "\"id\":" ID ",\"value\":" NUM END,LAB_AGENT_RUNTIME,false},
 {"experiment.create","Create immutable-revision recording",OBJ "\"stride\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":10000}" END,LAB_AGENT_EXPERIMENT,false},
 {"experiment.run","Schedule experiment and seal on completion/failure",OBJ "\"id\":" ID ",\"steps\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100000}" END,LAB_AGENT_EXPERIMENT,false},
 {"experiment.store","Publish immutable results beneath host-authorized project directory",ONE_ID,LAB_AGENT_SAVE,false},
 {"experiment.list","Session experiments",EMPTY,LAB_AGENT_READ,false},
 {"experiment.status","Status, warnings, revision and channel count",ONE_ID,LAB_AGENT_READ,false},
 {"experiment.channels","Bounded channel discovery",OBJ "\"id\":" ID ",\"offset\":" NUM ",\"limit\":" NUM ",\"prefix\":" STR END,LAB_AGENT_READ,false},
 {"experiment.measure","Statistics from a completed experiment",OBJ "\"id\":" ID ",\"channel\":" NUM END,LAB_AGENT_READ,false},
 {"experiment.compare","Compare completed experiment scalar channels",OBJ "\"a\":" ID ",\"b\":" ID ",\"channel\":" NUM END,LAB_AGENT_READ,false},
 {"candidate.evaluate","Bounded objective and hard threshold assessment of completed run",OBJ "\"id\":" ID ",\"channel\":" NUM ",\"objective\":{\"type\":\"string\",\"enum\":[\"minimize\",\"maximize\"]},\"peak_limit\":" NUM ",\"constraint_channel\":" NUM END,LAB_AGENT_READ,false},
 {"session.inspect","Status, budgets and observable actions",EMPTY,LAB_AGENT_READ,false},
 {"session.audit","Bounded machine-readable action trail",PAGE,LAB_AGENT_READ,false},
 {"session.cancel","Cancel an open session: stop work, roll back an active transaction, keep the draft frozen for inspection; refused (INVALID_SESSION_STATE) once the session is applied, rejected, cancelled or ended",EMPTY,0,false},
 {"task.set","Create or edit a task (a template: objective, variables with range, step and the direction in which requirements are easier to meet, requirements, budget, engine); an edit of a task that has left DRAFT is refused with INVALID_TASK_STATE",OBJ "\"id\":" ID ",\"name\":" STR ",\"sense\":{\"type\":\"string\",\"enum\":[\"reach\",\"minimize\",\"maximize\"]},\"objective\":{\"type\":\"string\",\"enum\":[\"mass\",\"variable\"]},\"objective_variable\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":2},\"engine\":{\"type\":\"string\",\"enum\":[\"local\",\"external\"]},\"variables\":{\"type\":\"array\",\"maxItems\":3},\"requirements\":{\"type\":\"array\",\"maxItems\":8},\"max_evaluations\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":256},\"max_seconds\":{\"type\":\"number\",\"minimum\":0,\"maximum\":86400}" END,LAB_AGENT_EDIT,true},
 {"task.list","Tasks of the project with their state (the journal is the live editor's)",PAGE,LAB_AGENT_READ,false},
 {"task.inspect","One task: definition, state, run (engine, declared client, evaluations, summary, staleness, assumption), proposal and progress",ONE_ID,LAB_AGENT_READ,false},
 {"task.attempts","The attempts of a run: values, verdicts per requirement with confidence and scope, objective, mass, the reason in words",OBJ "\"id\":" ID ",\"offset\":{\"type\":\"integer\",\"minimum\":0},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":16}},\"required\":[\"id\"]}",LAB_AGENT_READ,false},
 {"task.proposal","The proposal of a finished run: what changes, the evidence, whether it is stale, whether it can be accepted",ONE_ID,LAB_AGENT_READ,false},
 {"task.point","The expressions to set for a grid point of a task and the definition hash the results of a session must carry to be used for it",OBJ "\"id\":" ID ",\"index\":{\"type\":\"array\",\"maxItems\":3}},\"required\":[\"id\",\"index\"]}",LAB_AGENT_READ,false},
 {"task.run","Start the deterministic engine of the core on a local task; stepped by the host, billed to the task budget (not to the session), one local run per host; poll task.inspect",OBJ "\"id\":" ID ",\"parallel\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":4}},\"required\":[\"id\"]}",LAB_AGENT_EDIT|LAB_AGENT_EXPERIMENT,false},
 {"task.cancel","Cancel a running task (the evaluation in progress is dropped, the attempts recorded are kept)",ONE_ID,LAB_AGENT_EDIT,false},
 {"task.claim","An external agent takes a task over: the identity it declares is recorded (unverified), the requirements and the project are frozen for the run",OBJ "\"id\":" ID ",\"client\":{\"type\":\"string\",\"maxLength\":60},\"version\":{\"type\":\"string\",\"maxLength\":30}},\"required\":[\"id\",\"client\"]}",LAB_AGENT_EDIT,false},
 {"task.attempt.record","Record an attempt of a claimed task: the grid indices of the point (or baseline:true); the CORE judges it against the frozen requirements on the results of this session for exactly that definition",OBJ "\"id\":" ID ",\"client\":{\"type\":\"string\",\"maxLength\":91},\"index\":{\"type\":\"array\",\"maxItems\":3},\"baseline\":{\"type\":\"boolean\"}},\"required\":[\"id\",\"client\"]}",LAB_AGENT_EDIT,false},
 {"task.propose","Propose the result of a claimed task: attempt (the core creates the variant) or variant (saved with draft.save_as_variant and committed); only a recorded admissible attempt backs a proposal",OBJ "\"id\":" ID ",\"client\":{\"type\":\"string\",\"maxLength\":91},\"attempt\":{\"type\":\"integer\",\"minimum\":0},\"variant\":" ID ",\"note\":" STR "},\"required\":[\"id\",\"client\"]}",LAB_AGENT_EDIT,false},
 {"task.finish","End a claimed task without a proposal: no_solution or closed",OBJ "\"id\":" ID ",\"client\":{\"type\":\"string\",\"maxLength\":91},\"outcome\":{\"type\":\"string\",\"enum\":[\"no_solution\",\"closed\"]},\"note\":" STR "},\"required\":[\"id\",\"client\",\"outcome\"]}",LAB_AGENT_EDIT,false},
 {"task.accept","Accept the proposal: the variant is promoted to the baseline in one undoable step; refused when the run is stale or the variant was edited",ONE_ID,LAB_AGENT_EDIT,false},
 {"task.reject","Reject the proposal: the variant stays in the project, archived",ONE_ID,LAB_AGENT_EDIT,false},
 {"task.clone","Copy a task into a new DRAFT (a task runs once: to run again, copy it)",OBJ "\"id\":" ID ",\"name\":" STR "},\"required\":[\"id\"]}",LAB_AGENT_EDIT,true},
 {"task.delete","Delete a task (refused while RUNNING); its run stays in the journal and in task.list (template_present false)",ONE_ID,LAB_AGENT_EDIT,true},
 {"task.purge","Remove the run and attempts of a task whose template was deleted (the only way the journal gives room back); refused while RUNNING and while the template exists",ONE_ID,LAB_AGENT_EDIT,false},
 {"session.permissions","Only downgrade capabilities; refused once the session is finished (its mask is part of its recorded outcome)",OBJ "\"permissions\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":63}" END,0,false}
};
void lab_agent_redact(char *text){
    const char *keys[]={"OPENAI_API_KEY","ANTHROPIC_API_KEY","LAB_AGENT_SECRET"};
    for(size_t k=0;k<sizeof keys/sizeof *keys;k++){const char *secret=getenv(keys[k]);if(!secret||strlen(secret)<4)continue;size_t n=strlen(secret);char *at=text;while((at=strstr(at,secret))!=NULL){memset(at,'*',n);at+=n;}}
}
static void redact_json(char *text){
    const char *keys[]={"OPENAI_API_KEY","ANTHROPIC_API_KEY","LAB_AGENT_SECRET"};
    for(size_t k=0;k<sizeof keys/sizeof *keys;k++){
        const char *secret=getenv(keys[k]);if(!secret||strlen(secret)<4)continue;
        char encoded[8192];LabJsonWriter w={encoded,0,sizeof encoded,false};lab_json_quote(&w,secret);if(w.failed)continue;encoded[w.size-1]=0;const char *pattern=encoded+1;size_t n=strlen(pattern);bool string=false,escape=false;
        for(char *at=text;*at;at++){
            if(string&&!escape&&!strncmp(at,pattern,n)){memset(at,'*',n);at+=n-1;continue;}
            if(escape){escape=false;continue;}if(*at=='\\'&&string){escape=true;continue;}if(*at=='"')string=!string;
        }
    }
}
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
double lab_agent_now(void){return lab_monotonic_seconds();}
static uint64_t revision(const LabEditor *e){return lab_project_revision(lab_project(e));}
static LabEditor *editor(LabAgentHost *h,AgentSession *s){return s&&s->draft?s->draft:h->live;}
static void discard(AgentSession *s){lab_editor_destroy(s->draft);lab_editor_destroy(s->base);s->draft=s->base=NULL;s->base_revision=0;}
LabAgentHost *lab_agent_create(LabEditor *live,unsigned permissions,const char *directory){if(!live||permissions>LAB_AGENT_ALL||!directory||strlen(directory)>=512)return NULL;LabAgentHost *h=calloc(1,sizeof *h);if(h){h->limits=(LabAgentLimits){LAB_AGENT_SESSIONS_DEFAULT,LAB_AGENT_EXPERIMENTS_DEFAULT,lab_available_memory_bytes()*0.25};h->live=live;h->permissions=permissions;strcpy(h->save_directory,directory);h->jobs=lab_jobs_create(1);if(!h->jobs){free(h);return NULL;}}return h;}
void lab_agent_destroy(LabAgentHost *h){if(!h)return;lab_agent_tasks_close(h);lab_jobs_destroy(h->jobs);   /* cancel, wait, free: no worker outlives the sessions whose results it would publish */
    for(size_t i=0;i<h->count;i++){AgentSession *s=h->sessions+i;discard(s);lab_simulation_destroy(s->simulation);for(size_t k=0;k<s->run_count;k++)lab_experiment_destroy(s->runs[k]);for(size_t k=0;k<s->structural_count;k++)lab_structural_result_destroy(s->structural_runs[k]);for(size_t k=0;k<s->fluid_count;k++)lab_cfd_destroy(s->fluid_runs[k]);lab_cfd_cache_destroy(s->cfd_cache);lab_fem_cache_destroy(s->fem_cache);lab_structural_workspace_destroy(s->structural_workspace);for(size_t k=0;k<s->thermal_fem_count;k++)lab_thermal_fem_destroy(s->thermal_fem_runs[k]);for(size_t k=0;k<s->verification_count;k++)lab_verification_destroy(s->verification_runs[k]);free(s->audit);}free(h);}
size_t lab_agent_session_count(const LabAgentHost *h){return h?h->count:0;}
const char *lab_agent_session_token(const LabAgentHost *h,size_t i){return h&&i<h->count?h->sessions[i].token:NULL;}
static AgentSession *session(LabAgentHost *h,const char *token){if(token)for(size_t i=0;i<h->count;i++)if(!strcmp(h->sessions[i].token,token))return h->sessions+i;return NULL;}
bool lab_agent_transaction_active(LabAgentHost *h,const char *token){AgentSession *s=session(h,token);return s&&s->draft&&lab_in_transaction(s->draft);}
void lab_agent_disconnect(LabAgentHost *h,const char *token){AgentSession *s=session(h,token);if(s&&s->draft&&lab_in_transaction(s->draft)){(void)lab_rollback(s->draft);(void)agent_session_move(s,AGENT_EVENT_DISCONNECTED,NULL);}}
/* UI-4 step 4e: the window applies an open draft and the session goes on (include/lab/agent.h). No tool, no state of the machine: the host does it between calls, on its
   one thread, like the window's former draft.commit. */
static size_t draft_changes(const AgentSession *s){char buffer[320];LabJsonWriter w={buffer,0,sizeof buffer,false};lab_agent_diff_page(&w,s,0,0);const char *t=w.failed?NULL:strstr(buffer,"\"total\":");return t?(size_t)strtoull(t+8,NULL,10):1;}
static AgentSession *open_draft(LabAgentHost *h,size_t index){if(!h||index>=h->count)return NULL;AgentSession *s=h->sessions+index;return !agent_state_terminal(s->state)&&s->draft&&s->base?s:NULL;}
size_t lab_agent_draft_changes(LabAgentHost *h,size_t index){const AgentSession *s=open_draft(h,index);return s?draft_changes(s):0;}
LabResult lab_agent_draft_apply(LabAgentHost *h,size_t index,bool *applied){
    if(applied)*applied=false;AgentSession *s=open_draft(h,index);if(!s)return res(LAB_NOT_FOUND,0,"the session has no open draft");
    if(lab_in_transaction(s->draft)||lab_in_transaction(h->live))return res(LAB_CONFLICT,0,"a transaction is open: the draft is applied once it ends");
    if(s->base_revision!=revision(h->live))return res(LAB_CONFLICT,0,"live revision changed since the draft's base: it is never forced");
    if(!draft_changes(s))return res(LAB_OK,0,"nothing new in the draft");
    LabEditor *base=lab_editor_fork(s->draft);if(!base)return res(LAB_OOM,0,"draft allocation failed");   /* the new base is what the live project will hold */
    LabResult r=lab_editor_publish(h->live,s->draft,s->base_revision);if(r.code){lab_editor_destroy(base);return r;}
    lab_editor_destroy(s->base);s->base=base;s->base_revision=revision(h->live);s->stale_draft=s->stale_live=0;s->synced_draft=revision(s->draft);
    (void)lab_agent_keep_session_results(h,s);if(applied)*applied=true;
    return res(LAB_OK,0,"the draft's changes are in the live project; the session goes on with the same draft");
}
LabDraftState lab_agent_draft_follow(LabAgentHost *h,size_t index){
    AgentSession *s=open_draft(h,index);if(!s)return LAB_DRAFT_NONE;uint64_t live=revision(h->live),dr=revision(s->draft);
    if(s->base_revision==live)return LAB_DRAFT_CURRENT;
    if(lab_in_transaction(s->draft)||lab_in_transaction(h->live))return LAB_DRAFT_BUSY;
    if(s->stale_draft==dr&&s->stale_live==live)return LAB_DRAFT_STALE;
    if(draft_changes(s)){s->stale_draft=dr;s->stale_live=live;return LAB_DRAFT_STALE;}   /* the agent's own changes on an older model: the person decides */
    LabEditor *base=lab_editor_fork(h->live);if(!base)return LAB_DRAFT_BUSY;
    if(lab_editor_publish(s->draft,h->live,dr).code){lab_editor_destroy(base);s->stale_draft=dr;s->stale_live=live;return LAB_DRAFT_STALE;}
    lab_editor_destroy(s->base);s->base=base;s->base_revision=live;s->stale_draft=s->stale_live=0;s->synced_draft=revision(s->draft);return LAB_DRAFT_FOLLOWED;
}
static unsigned get(const LabJson *j,unsigned a,const char *key){return lab_json_get(j,a,key);}
static const char *str(const LabJson *j,unsigned a,const char *key){return lab_json_string(j,get(j,a,key));}
static bool idarg(const LabJson *j,unsigned a,const char *key,LabId *v){return lab_json_id(j,get(j,a,key),v);}
static bool number(const LabJson *j,unsigned a,const char *key,double *v){return lab_json_number(j,get(j,a,key),v);}
static bool uintarg(const LabJson *j,unsigned a,const char *key,unsigned def,unsigned max,unsigned *v){unsigned n=get(j,a,key);double d;if(!n){*v=def;return true;}if(!lab_json_number(j,n,&d)||d<0||d>max||floor(d)!=d)return false;*v=(unsigned)d;return true;}
static void quote_field(LabJsonWriter *w,const char *key,const char *value){lab_json_quote(w,key);lab_json_write(w,":");lab_json_quote(w,value);}
static bool schema_valid(const LabJson *j,unsigned a,const char *schema,char *reason,size_t cap){
    snprintf(reason,cap,"expected an arguments object");
    LabJson sj;if(!lab_json_parse(&sj,schema))return false;unsigned props=get(&sj,1,"properties");bool ok=a&&j->nodes[a].type==LJ_OBJECT;
    unsigned index=0;
    for(unsigned n=ok?j->nodes[a].child:0;n;n=j->nodes[n].next){
        index++;
        unsigned spec=get(&sj,props,j->nodes[n].key);
        if(!spec){snprintf(reason,cap,"unknown argument at position %u",index);ok=false;break;}
        snprintf(reason,cap,"argument '%s' does not match the tool schema",j->nodes[n].key);
        const char *type=str(&sj,spec,"type");LabJsonType actual=j->nodes[n].type;
        if(!type||(!strcmp(type,"string")&&actual!=LJ_STRING)||(!strcmp(type,"array")&&actual!=LJ_ARRAY)||(!strcmp(type,"integer")&&actual!=LJ_NUMBER)||(!strcmp(type,"number")&&actual!=LJ_NUMBER)){ok=false;break;}
        if(actual==LJ_NUMBER){double d,limit;lab_json_number(j,n,&d);if((!strcmp(type,"integer")&&floor(d)!=d)||(number(&sj,spec,"minimum",&limit)&&d<limit)||(number(&sj,spec,"maximum",&limit)&&d>limit))ok=false;}
        if(actual==LJ_STRING){double limit;if(number(&sj,spec,"maxLength",&limit)&&strlen(j->nodes[n].text)>limit)ok=false;unsigned en=get(&sj,spec,"enum");if(en){bool match=false;for(unsigned v=sj.nodes[en].child;v;v=sj.nodes[v].next)if(!strcmp(j->nodes[n].text,sj.nodes[v].text))match=true;if(!match)ok=false;}}
        if(!ok)break;
    }
    lab_json_free(&sj);return ok;
}
static void summary(LabJsonWriter *w,const LabProject *p,const LabEditor *live){lab_json_write(w,"{\"revision\":\"%" PRIu64 "\",\"units\":\"SI\",\"coordinates\":\"right handed X right Y forward Z up\",\"counts\":{",lab_project_revision(p));for(size_t i=0;i<lab_agent_record_count();i++){const AgentRecord *r=lab_agent_record_at(i);if(i)lab_json_write(w,",");lab_json_quote(w,r->name);lab_json_write(w,":%zu",r->count(p));}lab_json_write(w,"}");if(live){lab_json_write(w,",\"unsaved\":");lab_agent_unsaved_json(w,live);}lab_json_write(w,"}");}
static void statistics(LabJsonWriter *w,const LabChannelStatistics *v){lab_json_write(w,"{\"min\":%.17g,\"max\":%.17g,\"final\":%.17g,\"peak\":%.17g,\"rms\":%.17g}",v->minimum,v->maximum,v->final,v->peak,v->rms);}
static unsigned runtime_warnings(const LabSimulationInstance *sim){const LabCouplingDiagnostics *c=sim?lab_simulation_coupling(sim):NULL;unsigned warnings=c?c->warnings:0;
    const LabMixedSignal *mixed=sim?lab_simulation_mixed(sim):NULL;
    if(mixed)warnings|=lab_mixed_diagnostics(mixed)->warnings|lab_circuit_diagnostics(lab_mixed_circuit(mixed))->warnings;
    const LabThermalDiagnostics *thermal=lab_thermal_diagnostics(lab_simulation_thermal(sim));
    const LabFluidDiagnostics *fluid=lab_fluid_network_diagnostics(lab_simulation_fluid(sim));
    return warnings|(thermal?thermal->warnings<<8:0)|(fluid?fluid->warnings<<16:0);}
static void run_summary(LabJsonWriter *w,AgentSession *s,size_t k){LabExperiment *e=s->runs[k];lab_json_write(w,"{\"id\":\"%zu\",\"revision\":\"%" PRIu64 "\",\"complete\":%s,\"pending_steps\":%u,\"samples\":%zu,\"channels\":%zu,\"warnings\":%u,\"status\":",k+1,lab_experiment_revision(e),lab_experiment_complete(e)?"true":"false",s->run_pending[k],lab_experiment_samples(e),lab_experiment_channels(e),runtime_warnings(lab_experiment_simulation(e)));lab_json_quote(w,lab_code_name(s->run_result[k].code));lab_json_write(w,"}");}
static void status(LabJsonWriter *w,LabAgentHost *h,AgentSession *s){lab_json_write(w,"{\"session\":");lab_json_quote(w,s->token);lab_json_write(w,",\"status\":");lab_json_quote(w,s->status);lab_json_write(w,",\"provider\":");lab_json_quote(w,s->provider);lab_json_write(w,",\"model\":");lab_json_quote(w,s->model);lab_json_write(w,",\"goal\":");lab_json_quote(w,s->goal);lab_json_write(w,",\"revision\":\"%" PRIu64 "\",\"live_revision\":\"%" PRIu64 "\",\"base_revision\":\"%" PRIu64 "\",\"draft\":%s,\"permissions\":%u,\"calls\":%u,\"max_calls\":%u,\"steps\":%u,\"max_steps\":%u,\"experiments\":%zu,\"elapsed\":%.6f,\"timeout\":%.6f,\"final\":",revision(editor(h,s)),revision(h->live),s->base_revision,s->draft?"true":"false",s->permissions,s->calls,s->max_calls,s->steps,s->max_steps,AGENT_EXPERIMENTS(s),lab_agent_now()-s->started,s->timeout);lab_json_quote(w,s->final);lab_json_write(w,",\"max_experiments\":%u,\"retained_bytes\":%.0f}",s->max_experiments,lab_agent_retained_bytes(s));}
static void record_transform(LabJsonWriter *w,const LabProject *p,LabId id){const LabComponent *c=lab_component(p,id,LAB_TRANSFORM);if(c){const LabTransform *t=&c->value.transform;lab_json_write(w,",\"transform\":{\"position\":[%.17g,%.17g,%.17g],\"rotation\":[%.17g,%.17g,%.17g],\"scale\":[%.17g,%.17g,%.17g]}",t->position[0],t->position[1],t->position[2],t->rotation[0],t->rotation[1],t->rotation[2],t->scale[0],t->scale[1],t->scale[2]);}}
static LabResult list_records(LabJsonWriter *w,const LabProject *p,const AgentRecord *r,const LabJson *j,unsigned a,bool inspect,bool parts){
    LabId id=0,part=0;unsigned offset,limit;if(!uintarg(j,a,"offset",0,LAB_LIMIT,&offset)||!uintarg(j,a,"limit",32,64,&limit)||!limit)return res(LAB_INVALID,0,"invalid pagination");
    if(inspect&&!idarg(j,a,"id",&id))return res(LAB_INVALID,0,"ID required");
    if(get(j,a,"part")&&!idarg(j,a,"part",&part))return res(LAB_INVALID,0,"invalid part ID");
    const char *prefix=str(j,a,"prefix");unsigned type=0;bool filter_type=get(j,a,"type")!=0;if(filter_type&&!uintarg(j,a,"type",0,100,&type))return res(LAB_INVALID,0,"invalid type filter");
    size_t matched=0,emitted=0;lab_json_write(w,"{\"items\":[");
    for(size_t k=0;k<r->count(p);k++){const void *v=r->at(p,k);LabId current=*(const LabId*)v;if(inspect&&id!=current)continue;if(parts&&((const LabEntity*)v)->type!=LAB_PART)continue;bool include=true;
        for(size_t f=0;f<r->field_count;f++){const AgentField *field=r->fields+f;const char *ptr=(const char*)v+field->offset;if(part&&!strcmp(field->name,"part")&&*(const LabId*)ptr!=part)include=false;if(filter_type&&!strcmp(field->name,"type")&&*(const unsigned*)ptr!=type)include=false;if(prefix&&!strcmp(field->name,"name")&&strncmp(ptr,prefix,strlen(prefix)))include=false;}
        if(!include)continue;
        matched++;if(matched<=offset||emitted>=limit)continue;if(emitted++)lab_json_write(w,",");lab_agent_record_write(w,r,v);
        if(!strcmp(r->name,"entity")){w->size--;w->data[w->size]=0;record_transform(w,p,current);lab_json_write(w,"}");}
        if(!strcmp(r->name,"device")&&!w->failed){w->size--;w->data[w->size]=0;const LabElectricalDevice *d=v;lab_json_write(w,",\"parameter_names\":[");for(unsigned slot=0;slot<12;slot++){if(slot)lab_json_write(w,",");const char *key=lab_device_parameter_name(d->type,slot);if(key)lab_json_quote(w,key);else lab_json_write(w,"null");}lab_json_write(w,"],\"terminals\":[");for(unsigned t=0;t<lab_device_terminal_count(d->type);t++){if(t)lab_json_write(w,",");const LabElectricalTerminal *terminal=lab_device_terminal(p,current,t);if(terminal)lab_agent_record_write(w,lab_agent_record("terminal"),terminal);else lab_json_write(w,"null");}lab_json_write(w,"]}");}
        if(inspect&&!strcmp(r->name,"feature")&&!w->failed){LabCadCache *cache=lab_cad_cache_create();if(!cache)return res(LAB_OOM,current,"evaluation cache allocation failed");LabResult evaluation=lab_cad_update(cache,p);const LabEvaluatedFeature *f=lab_cad_feature(cache,current);if(f)evaluation=f->status;w->size--;w->data[w->size]=0;lab_json_write(w,",\"evaluation\":{\"code\":");lab_json_quote(w,lab_code_name(evaluation.code));lab_json_write(w,",\"message\":");lab_json_quote(w,evaluation.message);if(f)lab_json_write(w,",\"generation\":%" PRIu64,f->generation);lab_json_write(w,"}}");lab_cad_cache_destroy(cache);}
        if(inspect&&!strcmp(r->name,"body")&&!w->failed){LabCadCache *cache=lab_cad_cache_create();if(!cache)return res(LAB_OOM,current,"mass cache allocation failed");LabMassProperties mass;LabResult evaluation=lab_mass_properties(p,cache,v,&mass);w->size--;w->data[w->size]=0;lab_json_write(w,",\"mass_evaluation\":{\"code\":");lab_json_quote(w,lab_code_name(evaluation.code));if(!evaluation.code){lab_json_write(w,",\"mass_kg\":%.17g,\"volume_m3\":%.17g,\"center_m\":[%.17g,%.17g,%.17g],\"analytic\":%s,\"tolerance\":%.17g,\"inertia_kg_m2\":[",mass.mass,mass.volume,mass.center.x,mass.center.y,mass.center.z,mass.analytic?"true":"false",mass.tolerance);for(unsigned slot=0;slot<9;slot++)lab_json_write(w,"%s%.17g",slot?",":"",mass.inertia[slot]);lab_json_write(w,"]");}lab_json_write(w,"}}");lab_cad_cache_destroy(cache);}
        if(!strcmp(r->name,"parameter")&&!w->failed){LabQuantity q;LabResult evaluation=lab_parameter_value(p,current,&q);w->size--;w->data[w->size]=0;lab_json_write(w,",\"evaluation_code\":");lab_json_quote(w,lab_code_name(evaluation.code));if(!evaluation.code)lab_json_write(w,",\"value_SI\":%.17g",q.value);lab_json_write(w,"}");}
    }
    lab_json_write(w,"],\"total\":%zu,\"next_offset\":%zu}",matched,offset+emitted);if(inspect&&!matched)return res(LAB_NOT_FOUND,id,"record not found");return res(LAB_OK,id,"records inspected");
}
static bool vector(const LabJson *j,unsigned a,const char *key,double out[3]){unsigned n=get(j,a,key);if(!n)return true;if(j->nodes[n].type!=LJ_ARRAY)return false;unsigned k=0;for(unsigned c=j->nodes[n].child;c;c=j->nodes[c].next){if(k>=3||!lab_json_number(j,c,out+k++))return false;}return k==3;}
static LabResult dispatch(LabAgentHost *h,AgentSession *s,const char *name,const AgentRecord *record,const char *operation,const LabJson *j,unsigned a,LabJsonWriter *w){
    LabEditor *e=editor(h,s);const LabProject *p=lab_project(e);LabId id=0;LabResult r=res(LAB_OK,0,"ok");
    if(!strncmp(name,"compute.",8))return lab_agent_compute(s,name,j,a,w);
    if(!strncmp(name,"material.library.",17))return lab_agent_material_library(e,name,j,a,w);
    if(!strcmp(name,"device.parameter")){const char *parameter=str(j,a,"name");double value;if(!idarg(j,a,"id",&id)||!parameter||!number(j,a,"value",&value))return res(LAB_INVALID,0,"device ID, parameter name and finite SI value required");const LabElectricalDevice *d=lab_device(p,id);if(!d)return res(LAB_NOT_FOUND,id,"device not found");LabCommand c={.kind=LAB_SET_DEVICE,.id=id,.device=*d};for(unsigned k=0;k<12;k++){const char *key=lab_device_parameter_name(d->type,k);if(key&&!strcmp(key,parameter)){c.device.parameter[k]=value;return lab_apply(e,&c);}}return res(LAB_INVALID,id,"unknown named device parameter");}
    if(record){if(!strcmp(operation,"set")){LabResult applied=lab_agent_record_apply(e,record,j,a);if(!applied.code&&!strcmp(record->name,"structural.study"))lab_agent_study_idealization(w,lab_project(e),applied.id);return applied;}return list_records(w,p,record,j,a,!strcmp(operation,"inspect"),false);}
    if(!strcmp(name,"project.inspect")||!strcmp(name,"mechanics.inspect")||!strcmp(name,"electrical.inspect")){summary(w,p,!strcmp(name,"project.inspect")?h->live:NULL);return r;}
    if(!strcmp(name,"verification.refine_mesh")||!strcmp(name,"verification.refine_timestep")){if(!idarg(j,a,"id",&id))return res(LAB_INVALID,0,"verification definition ID required");const LabVerificationDefinition *v=lab_verification_study(p,id);if(!v)return res(LAB_NOT_FOUND,id,"verification definition missing");bool mesh=!strcmp(name,"verification.refine_mesh");if(mesh?(v->kind!=0):(v->kind!=1&&v->kind!=3))return res(LAB_INVALID,id,"refinement coordinate differs from requested tool");LabCommand c={.kind=LAB_SET_VERIFICATION,.id=id,.verification=*v};c.verification.initial/=v->ratio;return lab_apply(e,&c);}
    if(!strncmp(name,"requirement.",12)||!strncmp(name,"variant.",8)||!strcmp(name,"draft.save_as_variant"))return lab_agent_requirement(h,s,p,name,j,a,w);
    if(!strncmp(name,"task.",5))return lab_agent_task(h,s,p,name,j,a,w);
    if(!strncmp(name,"result.",7)||!strcmp(name,"project.unsaved"))return lab_agent_results(h,s,p,name,j,a,w);
    if(!strcmp(name,"host.resources")||!strcmp(name,"result.unload"))return lab_agent_resources(h,s,name,j,a,w);
    if(!strcmp(name,"structural.idealization.assess")||!strcmp(name,"structural.study.assumptions"))return lab_agent_assumptions(h,s,p,name,j,a,w);
    if(!strncmp(name,"solve.",6))return lab_agent_jobs(h,s,p,name,j,a,w);
    /* a variant is solved as the definition it materializes: the result keeps that frozen definition, so it is found again by its hash (requirement.evaluate, variant.compare) whichever variant produced it */
    if((!strcmp(name,"structural.solve")||!strcmp(name,"verification.study.run"))&&get(j,a,"variant")){
        LabId variant;if(!idarg(j,a,"variant",&variant))return res(LAB_INVALID,0,"variant must be an ID string (\"0\" is the baseline)");
        LabEditor *materialized=NULL;LabResult m=lab_variant_materialize(p,variant,&materialized);if(m.code)return m;
        LabResult solved=!strcmp(name,"structural.solve")?lab_agent_structural(h,s,lab_project(materialized),name,j,a,w):lab_agent_verification(h,s,lab_project(materialized),name,j,a,w);
        lab_editor_destroy(materialized);return solved;
    }
    if(!strcmp(name,"verification.study.run")||!strncmp(name,"verification.result.",20))return lab_agent_verification(h,s,p,name,j,a,w);
    if(!strncmp(name,"thermal_fem.",12))return lab_agent_thermal_fem(h,s,p,name,j,a,w);
    if(!strncmp(name,"fluid.",6)&&strcmp(name,"fluid.delete"))return lab_agent_fluid(h,s,p,name,j,a,w);
    if(!strcmp(name,"verification.suggest")){
        const char *domain=lab_json_string(j,lab_json_get(j,a,"domain"));if(!domain)return res(LAB_INVALID,0,"domain required");
        bool spatial=!strcmp(domain,"structural")||!strcmp(domain,"cfd"),temporal=strcmp(domain,"structural")!=0;
        lab_json_write(w,"{\"verification_version\":1,\"claim\":\"UNVERIFIED\",\"checks\":[\"solver residual and convergence\",\"conservation with explicit model sinks\",\"model validity warnings\",\"solver tolerance refinement\"");
        if(spatial)lab_json_write(w,",\"at least three spatial refinement levels with unchanged design\"");
        if(temporal)lab_json_write(w,",\"at least three time or macro-step refinement levels\"");
        lab_json_write(w,"],\"guidance\":\"Keep all non-refined settings fixed. Extrapolation needs systematic monotonic refinement. Field comparisons require compatible sampling.\"}");return res(LAB_OK,0,"applicable checks proposed");
    }
    if(!strncmp(name,"structural.",11)&&strcmp(name,"structural.delete"))return lab_agent_structural(h,s,p,name,j,a,w);
    if(!strcmp(name,"thermal.inspect")){
        unsigned offset,limit;if(!uintarg(j,a,"offset",0,4096,&offset)||!uintarg(j,a,"limit",32,64,&limit)||!limit)return res(LAB_INVALID,0,"invalid thermal pagination");
        LabThermalRuntime *initial=NULL;const LabThermalRuntime *t=lab_simulation_thermal(s->simulation);
        const LabProject *definition=t?lab_simulation_definition(s->simulation):p;
        if(!t){r=lab_thermal_create(p,&initial);if(r.code)return r;t=initial;}
        const LabThermalDiagnostics *d=lab_thermal_diagnostics(t);
        lab_json_write(w,"{\"state\":\"%s\",\"total\":%zu,\"time_s\":%.17g,\"steps\":%" PRIu64 ",\"warnings\":%u,\"energy_residual_J\":%.17g,\"roundoff_residual_W\":%.17g,\"nonlinear_iterations\":%u,\"items\":[",initial?"initial_candidate":"frozen_simulation",lab_thermal_node_count(definition),d->time,d->steps,d->warnings,d->energy_residual,d->roundoff_residual,d->nonlinear_iterations);
        size_t emitted=0;for(size_t k=offset;k<lab_thermal_node_count(definition)&&emitted<limit;k++,emitted++){
            const LabThermalState *v=lab_thermal_state_at(t,k);if(emitted)lab_json_write(w,",");
            lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"temperature_K\":%.17g,\"capacity_J_per_K\":%.17g,\"derived\":%s,\"analytic\":%s,\"warnings\":%u}",v->id,v->temperature,v->capacity,v->derived?"true":"false",v->analytic?"true":"false",v->warnings);
        }
        lab_json_write(w,"],\"next_offset\":%zu}",offset+emitted);lab_thermal_destroy(initial);return r;
    }
    if(!strcmp(name,"scene.inspect")||!strcmp(name,"part.list"))return list_records(w,p,lab_agent_record("entity"),j,a,false,!strcmp(name,"part.list"));
    if(!strcmp(name,"part.inspect")){if(!idarg(j,a,"id",&id))return res(LAB_INVALID,0,"part ID required");LabCadCache *cache=lab_cad_cache_create();if(!cache)return res(LAB_OOM,0,"cache allocation failed");r=lab_cad_update(cache,p);LabMeasurements m;if(!r.code)r=lab_cad_measure(cache,id,&m);if(!r.code)lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"volume_m3\":%.17g,\"area_m2\":%.17g,\"centroid_m\":[%.17g,%.17g,%.17g],\"bounds_m\":[%.17g,%.17g,%.17g,%.17g,%.17g,%.17g]}",id,m.volume,m.area,m.centroid.x,m.centroid.y,m.centroid.z,m.minimum.x,m.minimum.y,m.minimum.z,m.maximum.x,m.maximum.y,m.maximum.z);lab_cad_cache_destroy(cache);return r;}
    if(!strcmp(name,"model_cards.list")){lab_json_write(w,"{\"items\":[");for(size_t k=0;k<lab_model_card_count();k++){const LabModelCard *c=lab_model_card_at(k);if(k)lab_json_write(w,",");lab_json_write(w,"{");quote_field(w,"name",c->name);lab_json_write(w,",\"version\":%u,",c->version);quote_field(w,"equations",c->equations);lab_json_write(w,",");quote_field(w,"assumptions",c->assumptions);lab_json_write(w,",");quote_field(w,"validity",c->validity);lab_json_write(w,",");quote_field(w,"validation",c->validation);lab_json_write(w,",");quote_field(w,"references",c->references);lab_json_write(w,"}");}lab_json_write(w,"]}");return r;}
    if(!strcmp(name,"warnings.list")){LabCadCache *cache=lab_cad_cache_create();if(!cache)return res(LAB_OOM,0,"cache allocation failed");r=lab_cad_update(cache,p);lab_json_write(w,"{\"cad_status\":");lab_json_quote(w,lab_code_name(r.code));lab_json_write(w,",\"items\":[");bool comma=false;for(size_t k=0;k<lab_feature_count(p);k++){const LabEvaluatedFeature *f=lab_cad_feature(cache,lab_feature_at(p,k)->id);if(f&&f->status.code){if(comma)lab_json_write(w,",");comma=true;lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"code\":",lab_feature_at(p,k)->id);lab_json_quote(w,lab_code_name(f->status.code));lab_json_write(w,",\"message\":");lab_json_quote(w,f->status.message);lab_json_write(w,"}");}}lab_json_write(w,"],\"runtime_warning_bits\":%u}",runtime_warnings(s->simulation));lab_cad_cache_destroy(cache);return res(LAB_OK,0,"warnings inspected");}
    if(!strcmp(name,"controller.io")){if(!idarg(j,a,"id",&id)||!lab_controller(p,id))return res(LAB_NOT_FOUND,id,"controller not found");lab_json_write(w,"{\"items\":[");bool comma=false;for(size_t k=0;k<lab_pin_count(p);k++){const LabControllerPin *pin=lab_pin_at(p,k);if(pin->controller==id){if(comma)lab_json_write(w,",");comma=true;lab_agent_record_write(w,lab_agent_record("pin"),pin);const LabMixedSignal *mixed=s->simulation?lab_simulation_mixed(s->simulation):NULL;const LabPinState *state=mixed?lab_mixed_pin(mixed,pin->id):NULL;if(state&&!w->failed){w->size--;w->data[w->size]=0;lab_json_write(w,",\"live\":{\"value\":%.17g,\"sampled\":%.17g,\"active_duty\":%.17g,\"level\":%u}}",state->value,state->sampled,state->active_duty,state->level);}}}lab_json_write(w,"]}");return r;}
    if(!strcmp(name,"draft.create")){if(lab_in_transaction(h->live))return res(LAB_CONFLICT,0,"live transaction must finish before creating a draft");if(s->draft)return res(LAB_CONFLICT,0,"draft already exists");s->draft=lab_editor_fork(h->live);s->base=lab_editor_fork(h->live);if(!s->draft||!s->base){discard(s);return res(LAB_OOM,0,"draft allocation failed or live transaction active");}s->base_revision=revision(h->live);s->synced_draft=revision(s->draft);status(w,h,s);return r;}
    if(!strcmp(name,"draft.inspect")||!strcmp(name,"session.inspect")){status(w,h,s);return r;}
    if(!strcmp(name,"draft.diff")){if(!s->draft)return res(LAB_CONFLICT,0,"no draft");unsigned offset,limit;if(!uintarg(j,a,"offset",0,100000,&offset)||!uintarg(j,a,"limit",32,64,&limit)||!limit)return res(LAB_INVALID,0,"invalid diff page");lab_agent_diff_page(w,s,offset,limit);return r;}
    if(!strcmp(name,"draft.discard")){if(!s->draft)return res(LAB_CONFLICT,0,"no draft to discard");discard(s);(void)agent_session_move(s,AGENT_EVENT_DISCARD,NULL);return r;}
    if(!strcmp(name,"draft.commit")){if(!s->draft)return res(LAB_CONFLICT,0,"no draft");r=lab_editor_publish(h->live,s->draft,s->base_revision);if(!r.code){discard(s);(void)agent_session_move(s,AGENT_EVENT_COMMIT,NULL);size_t kept=lab_agent_keep_session_results(h,s);lab_json_write(w,"{\"results_kept\":%zu,\"note\":\"the results of this session that are current for the baseline or a variant of the published project were copied into the project (result.list)\"}",kept);}return r;}
    if(!strncmp(name,"transaction.",12)){if(!s->draft)return res(LAB_CONFLICT,0,"create draft first");if(!strcmp(name+12,"begin"))return lab_begin(e);if(!strcmp(name+12,"commit"))return lab_commit(e);if(!strcmp(name+12,"rollback"))return lab_rollback(e);return lab_validate(p);}
    if(!strcmp(name,"project.undo"))return lab_undo(h->live);
    if(!strcmp(name,"project.redo"))return lab_redo(h->live);
    if(!strcmp(name,"project.save")){if(!h->save_directory[0])return res(LAB_IO,0,"host has no authorized save directory");r=lab_save(h->live,h->save_directory);if(!r.code){h->saved_revision=revision(h->live);h->save_serial++;lab_json_write(w,"{\"saved\":true,\"unsaved\":");lab_agent_unsaved_json(w,h->live);lab_json_write(w,"}");}return r;}
    if(!strcmp(name,"session.permissions")){unsigned bits;if(!uintarg(j,a,"permissions",s->permissions,63,&bits)||(bits&s->permissions)!=bits)return res(LAB_CONFLICT,0,"permissions may only be downgraded");s->permissions=bits;return r;}
    if(!strcmp(name,"session.cancel")){(void)agent_session_move(s,AGENT_EVENT_CANCEL,NULL);lab_agent_jobs_cancel(h,s);s->pending_steps=0;if(s->draft&&lab_in_transaction(s->draft))(void)lab_rollback(s->draft);for(size_t k=0;k<s->run_count;k++){s->run_pending[k]=0;if(!lab_experiment_complete(s->runs[k])){(void)lab_experiment_finish(s->runs[k]);s->run_result[k]=res(LAB_CONFLICT,0,"CANCELLED");}}return r;}
    if(!strcmp(name,"session.audit")){unsigned offset,limit;if(!uintarg(j,a,"offset",0,LAB_AGENT_CALLS,&offset)||!uintarg(j,a,"limit",32,64,&limit))return res(LAB_INVALID,0,"invalid page");lab_json_write(w,"{\"items\":[");for(size_t k=offset;k<s->audit_count&&k<offset+limit;k++){AgentAudit *v=s->audit+k;if(k!=offset)lab_json_write(w,",");lab_json_write(w,"{\"tool\":");lab_json_quote(w,v->tool);lab_json_write(w,",\"arguments\":%s,\"summary\":%s,\"before\":\"%" PRIu64 "\",\"after\":\"%" PRIu64 "\",\"failed\":%s,\"elapsed\":%.6f}",v->arguments,v->result,v->before,v->after,v->failed?"true":"false",v->time);}lab_json_write(w,"],\"total\":%zu}",s->audit_count);return r;}
    if(!strncmp(name,"simulation.",11)||!strncmp(name,"runtime.",8)){
        if(!strcmp(name,"simulation.create")){LabSimulationInstance *sim=NULL;r=lab_simulation_create(p,&sim);if(!r.code){lab_simulation_destroy(s->simulation);s->simulation=sim;s->pending_steps=0;}return r;}
        if(!s->simulation)return res(LAB_NOT_FOUND,0,"create simulation first");
        if(!strcmp(name,"simulation.reset")){s->pending_steps=0;return lab_simulation_reset(s->simulation);}
        if(!strcmp(name,"simulation.pause")){s->pending_steps=0;return lab_simulation_event(s->simulation,(LabRuntimeEvent){.type=LAB_EVENT_PAUSE,.scalar=1});}
        if(!strcmp(name,"simulation.run")){unsigned steps;if(!uintarg(j,a,"steps",1,100000,&steps)||!steps||s->pending_steps)return res(LAB_CONFLICT,0,"invalid steps or simulation busy");if(steps>s->max_steps-s->steps)return res(LAB_CONFLICT,0,"simulation budget exhausted");s->pending_steps=steps;return r;}
        if(!strncmp(name,"runtime.",8)){LabRuntimeEvent event={0};if(!idarg(j,a,"id",&event.target))return res(LAB_INVALID,0,"target ID required");if(!strcmp(name,"runtime.apply_impulse")){event.type=LAB_EVENT_IMPULSE;if(!number(j,a,"x",&event.value.x)||!number(j,a,"y",&event.value.y)||!number(j,a,"z",&event.value.z))return res(LAB_INVALID,0,"impulse XYZ in N s required");}else{event.type=LAB_EVENT_ACTUATOR;if(!number(j,a,"value",&event.scalar))return res(LAB_INVALID,0,"target required");}return lab_simulation_event(s->simulation,event);}
        const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s->simulation);lab_json_write(w,"{\"time_s\":%.17g,\"steps\":%" PRIu64 ",\"pending_steps\":%u,\"contacts\":%zu,\"residual\":%.17g,\"energy_J\":%.17g,\"warnings\":%u}",d->time,d->steps,s->pending_steps,d->contacts,d->residual,d->kinetic_energy+d->potential_energy,runtime_warnings(s->simulation));return r;
    }
    if(!strncmp(name,"experiment.",11)||!strcmp(name,"candidate.evaluate")){
        if(!strcmp(name,"experiment.create")){unsigned stride;if(!uintarg(j,a,"stride",10,10000,&stride)||!stride)return res(LAB_INVALID,0,"invalid sample stride");if(AGENT_EXPERIMENTS(s)>=s->max_experiments)return res(LAB_CONFLICT,0,"experiment budget exhausted");r=lab_experiment_create(p,stride,s->runs+s->run_count);if(!r.code){size_t k=s->run_count++;s->run_stride[k]=stride;s->run_result[k]=r;run_summary(w,s,k);r.id=k+1;}return r;}
        if(!strcmp(name,"experiment.list")){lab_json_write(w,"{\"items\":[");for(size_t k=0;k<s->run_count;k++){if(k)lab_json_write(w,",");run_summary(w,s,k);}lab_json_write(w,"]}");return r;}
        if(!strcmp(name,"experiment.compare")){LabId b;unsigned channel;if(!idarg(j,a,"a",&id)||!idarg(j,a,"b",&b)||!id||!b||id>s->run_count||b>s->run_count||!uintarg(j,a,"channel",0,100000,&channel))return res(LAB_INVALID,0,"invalid experiment or channel");LabExperimentComparison cmp;r=lab_experiment_compare(s->runs[id-1],s->runs[b-1],channel,channel,&cmp);if(!r.code){lab_json_write(w,"{\"a\":");statistics(w,&cmp.a);lab_json_write(w,",\"b\":");statistics(w,&cmp.b);lab_json_write(w,",\"final_difference\":%.17g,\"rms_difference\":%.17g}",cmp.final_difference,cmp.rms_difference);}return r;}
        if(!idarg(j,a,"id",&id)||!id||id>s->run_count)return res(LAB_NOT_FOUND,id,"experiment not found");
        size_t k=(size_t)id-1;LabExperiment *run=s->runs[k];
        if(!strcmp(name,"experiment.store")){if(!h->save_directory[0])return res(LAB_IO,0,"no host-authorized result directory");return lab_experiment_store(run,h->save_directory);}
        if(!strcmp(name,"experiment.run")){unsigned steps;if(!uintarg(j,a,"steps",1,100000,&steps)||!steps||s->run_pending[k]||lab_experiment_complete(run))return res(LAB_CONFLICT,id,"invalid steps, running or immutable completed run");if(steps>s->max_steps-s->steps)return res(LAB_CONFLICT,0,"simulation budget exhausted");if(lab_experiment_channels(run)>1000000u/(lab_experiment_samples(run)+steps/s->run_stride[k]+2))return res(LAB_CONFLICT,id,"experiment result budget exceeds one million scalar values");s->run_pending[k]=steps;run_summary(w,s,k);return r;}
        if(!strcmp(name,"experiment.status")){run_summary(w,s,k);return r;}
        if(!strcmp(name,"experiment.channels")){unsigned offset,limit;if(!uintarg(j,a,"offset",0,100000,&offset)||!uintarg(j,a,"limit",32,64,&limit))return res(LAB_INVALID,0,"invalid page");const char *prefix=str(j,a,"prefix");lab_json_write(w,"{\"items\":[");size_t count=0,matched=0;for(size_t c=0;c<lab_experiment_channels(run);c++){const LabMeasurementChannel *ch=lab_experiment_channel(run,c);if(prefix&&strncmp(ch->name,prefix,strlen(prefix)))continue;if(matched++<offset||count>=limit)continue;if(count++)lab_json_write(w,",");lab_json_write(w,"{\"channel\":%zu,\"source\":\"%" PRIu64 "\",\"kind\":%u,\"name\":",c,ch->source,ch->kind);lab_json_quote(w,ch->name);lab_json_write(w,",\"unit\":");lab_json_quote(w,ch->unit);lab_json_write(w,"}");}lab_json_write(w,"],\"total\":%zu}",matched);return r;}
        unsigned channel;if(!uintarg(j,a,"channel",0,100000,&channel))return res(LAB_INVALID,0,"invalid channel");if(!lab_experiment_complete(run))return res(LAB_CONFLICT,id,"wait for completed experiment");LabChannelStatistics v;r=lab_experiment_statistics(run,channel,&v);if(r.code)return r;
        if(!strcmp(name,"candidate.evaluate")){double threshold;const char *objective=str(j,a,"objective");if(!objective||!number(j,a,"peak_limit",&threshold))return res(LAB_INVALID,0,"objective and peak_limit required");unsigned constraint_channel;if(!uintarg(j,a,"constraint_channel",channel,100000,&constraint_channel))return res(LAB_INVALID,0,"invalid constraint channel");LabChannelStatistics constraint;r=lab_experiment_statistics(run,constraint_channel,&constraint);if(r.code)return r;lab_json_write(w,"{\"feasible\":%s,\"score\":%.17g,\"constraint_peak\":%.17g,\"sampled_metrics\":true,\"metric\":",constraint.peak<=threshold?"true":"false",!strcmp(objective,"maximize")?-v.final:v.final,constraint.peak);statistics(w,&v);lab_json_write(w,"}");}else statistics(w,&v);return r;
    }
    LabCommand c={0};if(!strcmp(name,"part.create")){const char *n=str(j,a,"name");if(!n||strlen(n)>=sizeof c.name)return res(LAB_INVALID,0,"name required, max 95 bytes");strcpy(c.name,n);c.kind=LAB_CREATE_PART;return lab_apply(e,&c);}
    if(!idarg(j,a,"id",&c.id))return res(LAB_INVALID,0,"ID required");
    if(!strcmp(name,"entity.rename")){const char *n=str(j,a,"name");if(!n||strlen(n)>=sizeof c.name)return res(LAB_INVALID,0,"name required");strcpy(c.name,n);c.kind=LAB_RENAME;}
    else if(!strcmp(name,"entity.reparent")){c.kind=LAB_REPARENT;if(!idarg(j,a,"parent",&c.parent))return res(LAB_INVALID,0,"parent required");}
    else if(!strcmp(name,"entity.transform")){const LabComponent *t=lab_component(p,c.id,LAB_TRANSFORM);if(!t)return res(LAB_NOT_FOUND,c.id,"transform missing");c.kind=LAB_SET_TRANSFORM;c.transform=t->value.transform;if(!vector(j,a,"position",c.transform.position)||!vector(j,a,"rotation",c.transform.rotation)||!vector(j,a,"scale",c.transform.scale))return res(LAB_INVALID,0,"three finite numbers required");}
    else if(!strcmp(name,"entity.delete"))c.kind=LAB_DELETE;
    else if(!strcmp(name,"feature.delete"))c.kind=LAB_DELETE_FEATURE;
    else if(!strcmp(name,"joint.delete"))c.kind=LAB_DELETE_JOINT;
    else if(!strcmp(name,"fluid.delete"))c.kind=LAB_DELETE_FLUID;
    else if(!strcmp(name,"structural.delete"))c.kind=LAB_DELETE_STRUCTURAL;
    else if(!strcmp(name,"thermal.delete"))c.kind=LAB_DELETE_THERMAL;
    else if(!strcmp(name,"device.delete"))c.kind=LAB_DELETE_ELECTRICAL;
    else return res(LAB_NOT_FOUND,0,"tool not implemented");
    return lab_apply(e,&c);
}
static const Tool *lookup(const char *name,const AgentRecord **record,const char **operation){
    *record=NULL;*operation=NULL;for(size_t k=0;k<sizeof tools/sizeof *tools;k++)if(!strcmp(name,tools[k].name))return tools+k;
    const char *dot=strrchr(name,'.');if(!dot||dot-name>=64)return NULL;char group[64];memcpy(group,name,(size_t)(dot-name));group[dot-name]=0;*record=lab_agent_record(group);if(!*record)return NULL;
    *operation=dot+1;static const Tool read={"","Record inspection",PAGE,LAB_AGENT_READ,false},write={"","Validated definition edit",EMPTY,LAB_AGENT_EDIT,true};
    if(!strcmp(*operation,"list")||!strcmp(*operation,"inspect"))return &read;
    if(!strcmp(*operation,"set"))return &write;
    *record=NULL;return NULL;
}
static void describe(LabJsonWriter *w,const char *name,const Tool *t,const AgentRecord *r,const char *op){
    lab_json_write(w,"{\"name\":");lab_json_quote(w,name);lab_json_write(w,",\"version\":1,\"description\":");lab_json_quote(w,r?r->description:t->description);
    lab_json_write(w,",\"permissions\":%u,\"mutating\":%s,\"may_run_simulation\":%s,\"input_schema\":",t->permission,(t->mutates||!strcmp(name,"draft.commit")||!strcmp(name,"project.undo")||!strcmp(name,"project.redo"))?"true":"false",t->permission&(LAB_AGENT_SIMULATE|LAB_AGENT_EXPERIMENT)?"true":"false");
    if(r&&!strcmp(op,"set"))lab_agent_record_schema(w,r);else lab_json_write(w,"%s",r&&!strcmp(op,"inspect")?ONE_ID:t->schema);
    const char *required=NULL;
    if(!strcmp(name,"part.create"))required="\"name\"";
    if(!strcmp(name,"entity.rename"))required="\"id\",\"name\"";
    if(!strcmp(name,"entity.reparent"))required="\"id\",\"parent\"";
    if(!strcmp(name,"entity.transform"))required="\"id\"";
    if(!strcmp(name,"device.parameter"))required="\"id\",\"name\",\"value\"";
    if(!strcmp(name,"runtime.apply_impulse"))required="\"id\",\"x\",\"y\",\"z\"";
    if(!strcmp(name,"runtime.set_actuator_target"))required="\"id\",\"value\"";
    if(!strcmp(name,"experiment.run"))required="\"id\"";
    if(!strcmp(name,"experiment.channels"))required="\"id\"";
    if(!strcmp(name,"experiment.measure"))required="\"id\"";
    if(!strcmp(name,"experiment.compare"))required="\"a\",\"b\"";
    if(!strcmp(name,"candidate.evaluate"))required="\"id\",\"objective\",\"peak_limit\"";
    if(required&&!w->failed){w->size--;w->data[w->size]=0;lab_json_write(w,",\"required\":[%s]}",required);}
    lab_json_write(w,",\"read_only\":%s",t->permission==LAB_AGENT_READ?"true":"false");
    lab_json_write(w,",\"output_schema\":{\"type\":\"object\",\"properties\":{\"revision\":%s,\"id\":%s,\"data\":{\"type\":\"object\"}},\"required\":[\"revision\",\"id\",\"data\"]},\"errors\":[",ID,ID);
    for(unsigned code=LAB_INVALID;code<=LAB_RESULT_FORMAT_UNSUPPORTED;code++){if(code!=LAB_INVALID)lab_json_write(w,",");lab_json_quote(w,lab_code_name((LabCode)code));}
    lab_json_write(w,",\"PERMISSION_DENIED\",\"PROJECT_REVISION_CONFLICT\",\"BUDGET_EXHAUSTED\",\"INVALID_SESSION_STATE\",\"INVALID_TASK_STATE\"]}");
}
static bool token(char out[33]){unsigned char bytes[16];int fd=open("/dev/urandom",O_RDONLY);if(fd<0)return false;size_t n=0;while(n<sizeof bytes){ssize_t got=read(fd,bytes+n,sizeof bytes-n);if(got<=0){close(fd);return false;}n+=(size_t)got;}close(fd);for(size_t k=0;k<16;k++)snprintf(out+k*2,3,"%02x",bytes[k]);return true;}
/* Window only. Never recycle an audit, an outcome under review, a provider
   reference or any work owned by a session. An expired unused slot holds only its audit allocation. */
static bool vacant(const AgentSession *s){
    return s->state==AGENT_ENDED&&!s->provider_owned&&!s->calls&&!s->audit_count&&
        !s->draft&&!s->base&&!s->simulation&&!s->job_count&&!AGENT_EXPERIMENTS(s);
}
size_t agent_free_slots(const LabAgentHost *h){
    size_t n=h->limits.max_sessions-h->count;
    if(h->window_auto_apply)for(size_t i=0;i<h->count;i++)n+=vacant(h->sessions+i);
    return n;
}
static LabResult create_session(LabAgentHost *h,const LabJson *j,unsigned a,AgentSession **out){
    size_t slot=h->count;
    if(slot>=h->limits.max_sessions&&h->window_auto_apply){
        for(size_t i=0;i<h->count;i++)if(vacant(h->sessions+i)){slot=i;break;}
        if(slot==h->count)return res(LAB_CONFLICT,0,"Window session limit reached. Export audits, save and reopen the project.");
    }
    if(slot>=h->limits.max_sessions)return res(LAB_CONFLICT,0,"session limit reached (a host admits a fixed number of sessions for its life: labctl serve --max-sessions raises it, host.resources says what is held); restart host after exporting audits");
    const char *goal=str(j,a,"goal"),*provider=str(j,a,"provider"),*model=str(j,a,"model");unsigned permissions,calls,steps,runs,iterations,seconds;
    if(!uintarg(j,a,"max_experiments",h->limits.max_experiments<LAB_AGENT_EXPERIMENTS_DEFAULT?h->limits.max_experiments:LAB_AGENT_EXPERIMENTS_DEFAULT,h->limits.max_experiments,&runs)){
        char reason[96];snprintf(reason,sizeof reason,"max_experiments must be an integer from 0 to %u on this host",h->limits.max_experiments);
        return res(LAB_INVALID,0,reason);
    }
    if(!goal||strlen(goal)>=1024||(provider&&strlen(provider)>=32)||(model&&strlen(model)>=96)||!uintarg(j,a,"permissions",h->permissions&31u,63,&permissions)||!uintarg(j,a,"max_calls",256,LAB_AGENT_CALLS,&calls)||!calls||!uintarg(j,a,"max_steps",100000,1000000,&steps)||!uintarg(j,a,"max_iterations",32,128,&iterations)||!uintarg(j,a,"timeout",h->window_auto_apply?3600:600,86400,&seconds)||!seconds)return res(LAB_INVALID,0,"invalid session fields or budget");
    if((permissions&h->permissions)!=permissions)return res(LAB_CONFLICT,0,"requested permissions exceed host capabilities");
    char fresh[33];if(!token(fresh))return res(LAB_IO,0,"session entropy unavailable");
    AgentSession *s=h->sessions+slot;
    AgentAudit *audit=s->audit?s->audit:calloc(LAB_AGENT_CALLS,sizeof *audit);
    if(!audit)return res(LAB_OOM,0,"audit allocation failed");
    memset(s,0,sizeof *s);s->audit=audit;strcpy(s->token,fresh);
    s->idle_timeout=h->window_auto_apply&&!get(j,a,"timeout");
    if(slot==h->count)h->count++;
    h->newest=slot;h->session_serial++;
    strcpy(s->goal,goal);lab_agent_redact(s->goal);strcpy(s->provider,provider?provider:"external");strcpy(s->model,model?model:"");agent_session_init(s);s->permissions=permissions;s->max_calls=calls;s->max_steps=steps;s->max_experiments=runs;s->max_iterations=iterations;s->timeout=seconds;s->last_activity=s->started=lab_agent_now();*out=s;return res(LAB_OK,0,"session created");
}
static void error(LabJsonWriter *w,int rpc,const char *code,LabResult r,const char *hint){
    const char *ending=code?NULL:lab_nonlinear_termination_for_code(r.code);
    lab_json_write(w,"\"error\":{\"code\":%d,\"message\":",rpc);lab_json_quote(w,r.message);lab_json_write(w,",\"data\":{\"code\":");lab_json_quote(w,code?code:lab_code_name(r.code));
    /* A nonlinear run that does not reach its target publishes nothing: say how it ended and that no result exists. */
    if(ending){lab_json_write(w,",\"termination\":");lab_json_quote(w,ending);lab_json_write(w,",\"complete\":false,\"result\":null");}
    lab_json_write(w,",\"id\":\"%" PRIu64 "\",\"hint\":",r.id);
    lab_json_quote(w,hint?hint:ending?"The load path did not reach its target and no result was published. This is not an estimate of the capacity: a limit point of a load-controlled path ends as STEP_TOO_SMALL because no equilibrium exists beyond it. Reduce the step, check the model, or use a displacement-controlled path.":"Inspect schemas and current revision; correct the request before retrying.");
    lab_json_write(w,"}}");
}
/* What a tool asks of the session state machine (session_state.c): the event, or -1 for reads, solves, experiments, project history and save, which never touch the lifecycle. */
static int session_event(const char *name,const Tool *t){
    if(!strcmp(name,"draft.create"))return AGENT_EVENT_DRAFT_CREATE;
    if(!strcmp(name,"draft.commit"))return AGENT_EVENT_COMMIT;
    if(!strcmp(name,"draft.discard"))return AGENT_EVENT_DISCARD;
    if(!strcmp(name,"session.cancel"))return AGENT_EVENT_CANCEL;
    if(t->mutates||!strcmp(name,"transaction.begin")||!strcmp(name,"transaction.commit")||!strcmp(name,"transaction.rollback")||!strcmp(name,"session.permissions"))return AGENT_EVENT_EDIT;
    return -1;
}
/* Ask allows evidence and proposals in the task journal. Decisions, stopping
   another run and purging its history remain local. Catalog edits require a draft. */
static bool needs_window_approval(const Tool *t,const char *name){
    if(t->permission&LAB_AGENT_SAVE)return true;
    if(t->mutates||!(t->permission&LAB_AGENT_EDIT))return false;
    if(!strcmp(name,"task.claim")||!strcmp(name,"task.attempt.record")||!strcmp(name,"task.propose")||
       !strcmp(name,"task.finish")||!strcmp(name,"task.run"))return false;
    return strcmp(name,"draft.create")&&strcmp(name,"draft.discard")&&strncmp(name,"transaction.",12);
}
static bool dispatch_request(LabAgentHost *h,const char *request,char *response,size_t capacity,bool local){

    LabJsonWriter w={response,0,capacity,false};if(!capacity)return false;response[0]=0;if(capacity<512)return false;LabJson j={0};
    if(!h||!lab_json_parse(&j,request)){lab_json_write(&w,"{\"jsonrpc\":\"2.0\",\"id\":null,");error(&w,j.allocation_failed?-32000:-32700,j.allocation_failed?"OUT_OF_MEMORY":"MALFORMED_JSON",res(j.allocation_failed?LAB_OOM:LAB_MALFORMED,0,j.allocation_failed?"JSON allocation failed":"invalid, oversized or too deeply nested JSON"),NULL);lab_json_write(&w,"}");return !w.failed;}
    unsigned rid=get(&j,1,"id"),params=get(&j,1,"params");const char *method=str(&j,1,"method"),*rpc=str(&j,1,"jsonrpc");LabResult r=res(LAB_OK,0,"ok");const char *ecode=NULL,*hint=NULL;int rpc_code=-32000;AgentSession *s=NULL;AgentAudit *audit=NULL;
    lab_json_write(&w,"{\"jsonrpc\":\"2.0\",\"id\":");lab_json_emit(&w,&j,rid);lab_json_write(&w,",");size_t start=w.size;
    if(!rpc||strcmp(rpc,"2.0")||!method||!rid||!(j.nodes[rid].type==LJ_STRING||j.nodes[rid].type==LJ_NUMBER)||!params||j.nodes[params].type!=LJ_OBJECT){r=res(LAB_INVALID,0,"JSON-RPC 2.0 request with id and object params required");rpc_code=-32600;goto done;}
    unsigned version;if(!uintarg(&j,params,"api_version",0,UINT32_MAX,&version)||version!=LAB_ENGINEERING_API_VERSION){r=res(LAB_VERSION,0,"engineering_api_version 2 required");goto done;}
    if(!strcmp(method,"api.info")){lab_json_write(&w,"\"result\":{\"engineering_api_version\":2,\"document_version\":%u,\"transports\":[\"stdio\",\"unix\"],\"id_encoding\":\"uint64 decimal string\",\"permissions\":{\"READ_PROJECT\":1,\"EDIT_PROJECT\":2,\"RUN_SIMULATION\":4,\"RUN_EXPERIMENT\":8,\"RUNTIME_CONTROL\":16,\"SAVE_PROJECT\":32},\"request_limit\":65535,\"result_limit\":262144,\"sessions\":8,\"tools\":%zu}",LAB_DOCUMENT_VERSION,sizeof tools/sizeof *tools+lab_agent_record_count()*3);goto done;}
    if(!strcmp(method,"tools.list")||!strcmp(method,"tools.describe")){
        if(!strcmp(method,"tools.describe")){const char *name=str(&j,params,"name"),*op;const AgentRecord *record;const Tool *t=name?lookup(name,&record,&op):NULL;if(!t){r=res(LAB_NOT_FOUND,0,"unknown tool");goto done;}lab_json_write(&w,"\"result\":");describe(&w,name,t,record,op);}
        else{unsigned offset,limit;if(!uintarg(&j,params,"offset",0,10000,&offset)||!uintarg(&j,params,"limit",32,64,&limit)){r=res(LAB_INVALID,0,"invalid page");goto done;}lab_json_write(&w,"\"result\":{\"items\":[");size_t total=sizeof tools/sizeof *tools+lab_agent_record_count()*3,n=0;for(size_t k=offset;k<total&&k<offset+limit;k++){const Tool *t;const AgentRecord *record=NULL;const char *op=NULL;char name[96];if(k<sizeof tools/sizeof *tools){t=tools+k;snprintf(name,sizeof name,"%s",t->name);}else{size_t x=k-sizeof tools/sizeof *tools;const char *ops[]={"list","inspect","set"};snprintf(name,sizeof name,"%s.%s",lab_agent_record_at(x/3)->name,ops[x%3]);t=lookup(name,&record,&op);}if(n++)lab_json_write(&w,",");describe(&w,name,t,record,op);}lab_json_write(&w,"],\"total\":%zu,\"next_offset\":%zu}",total,offset+n);}goto done;
    }
    if(!strcmp(method,"session.create")){r=create_session(h,&j,params,&s);if(!r.code){lab_json_write(&w,"\"result\":");status(&w,h,s);}goto done;}
    s=session(h,str(&j,params,"session"));if(!s){r=res(LAB_NOT_FOUND,0,"unknown session");ecode="PERMISSION_DENIED";goto done;}
    if(strcmp(method,"tools.call")){r=res(LAB_NOT_FOUND,0,"unknown method");rpc_code=-32601;goto done;}
    const char *name=str(&j,params,"name"),*operation;const AgentRecord *record;const Tool *t=name?lookup(name,&record,&operation):NULL;
    if(!t){r=res(LAB_NOT_FOUND,0,"unknown tool");rpc_code=-32601;goto done;}
    unsigned args=get(&j,params,"arguments");if(!args||j.nodes[args].type!=LJ_OBJECT){r=res(LAB_INVALID,0,"arguments object required");rpc_code=-32602;goto done;}
    bool control=!strcmp(name,"session.inspect")||!strcmp(name,"session.audit")||!strcmp(name,"session.cancel")||!strcmp(name,"solve.status")||!strcmp(name,"solve.cancel")||!strcmp(name,"task.inspect")||!strcmp(name,"task.list")||!strcmp(name,"project.unsaved")||!strcmp(name,"host.resources")||!strcmp(name,"draft.inspect")||!strcmp(name,"draft.diff")||!strcmp(name,"draft.discard");
    if(!local&&agent_window_ask(h)&&needs_window_approval(t,name)){
        r=res(LAB_CONFLICT,0,"Ask before applying: only the person in the window can publish or save changes, decide a proposal, cancel or purge a task, or change stored results. Leave a draft or task proposal for review.");
        /* Only the window's Ask policy gets this guidance. Unknown sessions
           and missing tool permissions are different failures. */
        if(!strcmp(name,"draft.commit"))
            hint="Do not retry. No commit was queued. Inspect draft.diff and leave the draft for local review.";
        else if(!strcmp(name,"project.save"))
            hint="Do not retry. The person uses Save in the window separately after approval.";
        else if(!strcmp(name,"task.accept")||!strcmp(name,"task.reject"))
            hint="Do not retry. Inspect task.proposal and leave Accept or Reject to the person on the task card.";
        else hint="Do not retry in Ask. Leave this action to the person in the window.";
        ecode="PERMISSION_DENIED";goto done;
    }
    if(!control&&s->audit_count>=LAB_AGENT_CALLS){r=res(LAB_CONFLICT,0,"audit capacity exhausted; export and close session");ecode="BUDGET_EXHAUSTED";(void)agent_session_move(s,AGENT_EVENT_END,"AUDIT_LIMIT");goto done;}
    if((s->permissions&t->permission)!=t->permission){r=res(LAB_CONFLICT,0,"tool permission denied");ecode="PERMISSION_DENIED";goto done;}
    if(!control&&(s->cancelled||s->calls>=s->max_calls||agent_expired(s,lab_agent_now()))){r=res(LAB_CONFLICT,0,"session cancelled or execution budget exhausted");ecode=s->cancelled?"CANCELLED":"BUDGET_EXHAUSTED";goto done;}
    {int event=session_event(name,t);if(event>=0){r=agent_session_can(s,(AgentEvent)event);if(r.code){ecode="INVALID_SESSION_STATE";goto done;}}}
    if(!control)s->calls++;
    if(s->audit_count<LAB_AGENT_CALLS&&strcmp(name,"session.audit")&&strcmp(name,"session.inspect")&&strcmp(name,"solve.status")&&strcmp(name,"task.inspect")&&strcmp(name,"task.list")){audit=s->audit+s->audit_count++;   /* a poll of a job or of a task is not an action: it would fill the 512-entry trail of a long solve or run */snprintf(audit->tool,sizeof audit->tool,"%s",name);LabJsonWriter aw={audit->arguments,0,sizeof audit->arguments,false};lab_json_emit(&aw,&j,args);if(aw.failed){strcpy(audit->arguments,"{\"rejected\":\"argument exceeds audit limit\"}");r=res(LAB_INVALID,0,"arguments exceed 4095 byte audit limit");goto done;}redact_json(audit->arguments);audit->before=revision(editor(h,s));audit->time=lab_agent_now()-s->started;}
    if(t->mutates&&!s->draft){r=res(LAB_CONFLICT,0,"persistent agent edits require draft.create");goto done;}
    LabId expected;if(get(&j,params,"expected_revision")){if(!idarg(&j,params,"expected_revision",&expected)){r=res(LAB_INVALID,0,"expected_revision must be decimal string");goto done;}uint64_t current=!strcmp(name,"draft.commit")||!strcmp(name,"project.undo")||!strcmp(name,"project.redo")?revision(h->live):revision(editor(h,s));if(expected!=current){r=res(LAB_CONFLICT,0,"project revision changed");ecode="PROJECT_REVISION_CONFLICT";goto done;}}
    else if(!strcmp(name,"project.undo")||!strcmp(name,"project.redo")){r=res(LAB_INVALID,0,"history edit requires expected_revision");goto done;}
    if(!strcmp(name,"draft.commit")&&s->draft&&s->base_revision!=revision(h->live)){r=res(LAB_CONFLICT,0,"live revision changed since draft creation");ecode="PROJECT_REVISION_CONFLICT";goto done;}
    char reason[192];
    if(!(record&&!strcmp(operation,"set"))&&!schema_valid(&j,args,record&&!strcmp(operation,"inspect")?ONE_ID:t->schema,reason,sizeof reason)){r=res(LAB_INVALID,0,reason);rpc_code=-32602;goto done;}
    lab_json_write(&w,"\"result\":{\"revision\":\"%" PRIu64 "\",\"id\":\"0\",\"data\":",revision(editor(h,s)));size_t data_start=w.size;
    double requested=lab_agent_now();
    r=dispatch(h,s,name,record,operation,&j,args,&w);
    if(!r.code&&s->idle_timeout&&!agent_state_terminal(s->state)&&!agent_expired(s,requested))s->last_activity=lab_agent_now();
    if(!r.code){if(w.size==data_start)lab_json_write(&w,"{}");lab_json_write(&w,",\"result_id\":\"%" PRIu64 "\",\"current_revision\":\"%" PRIu64 "\"}",r.id,revision(editor(h,s)));}
 done:
    if(r.code&&!ecode&&r.code==LAB_CONFLICT&&!strncmp(r.message,"INVALID_TASK_STATE",18))ecode="INVALID_TASK_STATE";
    if(r.code&&!ecode&&r.code==LAB_CONFLICT&&!strncmp(r.message,"RESOURCE_BUDGET",15))ecode="RESOURCE_BUDGET";
    if(r.code){if(s&&s->draft&&lab_in_transaction(s->draft)&&method&&!strcmp(method,"tools.call"))(void)lab_rollback(s->draft);w.size=start;w.failed=false;response[start]=0;error(&w,rpc_code,ecode,r,hint);}
    lab_json_write(&w,"}");
    if(w.failed){snprintf(response,capacity,"{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32000,\"message\":\"result exceeds limit; use pagination\",\"data\":{\"code\":\"RESULT_LIMIT\"}}}");}
    if(!audit&&s&&r.code&&method&&!strcmp(method,"tools.call")&&s->audit_count<LAB_AGENT_CALLS){
        audit=s->audit+s->audit_count++;const char *name=str(&j,params,"name");snprintf(audit->tool,sizeof audit->tool,"%.63s",name?name:"INVALID_TOOL_CALL");audit->before=revision(editor(h,s));audit->time=lab_agent_now()-s->started;LabJsonWriter aw={audit->arguments,0,sizeof audit->arguments,false};lab_json_emit(&aw,&j,get(&j,params,"arguments"));if(aw.failed)strcpy(audit->arguments,"{\"rejected\":\"argument exceeds audit limit\"}");redact_json(audit->arguments);
    }
    if(audit){audit->after=revision(editor(h,s));audit->failed=r.code!=LAB_OK;LabJsonWriter aw={audit->result,0,sizeof audit->result,false};lab_json_write(&aw,"{\"code\":");lab_json_quote(&aw,ecode?ecode:lab_code_name(r.code));lab_json_write(&aw,",\"id\":\"%" PRIu64 "\",\"message\":",r.id);lab_json_quote(&aw,r.message);lab_json_write(&aw,"}");
        if(strlen(response)<sizeof audit->result)strcpy(audit->result,response);
        redact_json(audit->result);
    }
    redact_json(response);
    lab_json_free(&j);return strlen(response)<capacity;
}
bool lab_agent_request(LabAgentHost *h,const char *request,char *response,size_t capacity){
    return dispatch_request(h,request,response,capacity,false);
}
bool lab_agent_local_request(LabAgentHost *h,const char *request,char *response,size_t capacity){
    return dispatch_request(h,request,response,capacity,true);
}
void lab_agent_tick(LabAgentHost *h,unsigned max_steps){
    if(!h)return;
    lab_agent_jobs_tick(h);
    lab_agent_tasks_tick(h);
    for(size_t n=0;n<h->count;n++){AgentSession *s=h->sessions+n;if(s->cancelled)continue;
        bool expired=agent_expired(s,lab_agent_now())||s->steps>=s->max_steps;
        if(expired){if(s->draft&&lab_in_transaction(s->draft))(void)lab_rollback(s->draft);s->pending_steps=0;for(size_t k=0;k<s->run_count;k++)if(s->run_pending[k]){s->run_pending[k]=0;s->run_result[k]=res(LAB_CONFLICT,0,"BUDGET_EXHAUSTED");(void)lab_experiment_finish(s->runs[k]);}(void)agent_session_move(s,AGENT_EVENT_END,"BUDGET_EXHAUSTED");continue;}
        unsigned work=0;while(s->pending_steps&&work<max_steps&&s->steps<s->max_steps){LabResult r=lab_simulation_step(s->simulation);s->steps++;work++;s->pending_steps--;if(r.code){s->pending_steps=0;(void)agent_session_move(s,AGENT_EVENT_SIMULATION_FAILED,NULL);break;}}
        for(size_t k=0;k<s->run_count&&work<max_steps;k++)while(s->run_pending[k]&&work<max_steps&&s->steps<s->max_steps){LabResult r=lab_experiment_step(s->runs[k]);s->steps++;work++;s->run_pending[k]--;if(r.code){s->run_result[k]=r;s->run_pending[k]=0;}if(!s->run_pending[k]){LabResult f=lab_experiment_finish(s->runs[k]);if(!s->run_result[k].code)s->run_result[k]=f;}}
    }
}
