# Agent architecture

`src/agent/json.c` owns bounded JSON syntax validation and encoding.
`records.c`/`record_catalog.inc` specify versioned fields explicitly and translate
record edits into existing `LabCommand` values. Internal offsetof access never
crosses the wire; no raw memory, pointer or binary struct serialization exists.
`api.c` owns canonical discovery, schema validation, permissions, sessions and
runtime dispatch. `diff.c` compares definition fields, independently of padding.

`lab_editor_fork` creates an independent candidate and `lab_editor_publish`
validates and atomically exchanges definitions through Command Core, recording
one history entry and preserving the ID high-water mark. The base revision must
still match. Simulation instances retain their own frozen definitions. Sessions,
provider conversations, caches and experiment timesteps never enter project undo.
Current project format is LAB 20 (LAB 21 with dynamics or phase-change records); Engineering API version is independently 2.
Only current contracts are supported; no migration or alias adapter exists.

`server.c` is an isolated POSIX transport. Eight bounded nonblocking clients are
serviced by the authoritative event loop. The native main thread polls it and
runs bounded simulation work before rendering. Headless hosts use the same loop.
There is no network thread mutating a project. A process lock protects ownership
of a loaded project's path; clients use the live socket instead of editing files.

`provider.c` owns a provider-independent bounded tool loop. Child processes only
wait/network/infer; normalized replies return to the main thread, which executes
Engineering API calls. The optional Python standard-library adapter translates
OpenAI Responses and Anthropic Messages. Local adapters use the strict line
protocol. No MCP, agent framework, embedded shell or mandatory model exists.

Sessions own a candidate/base pair, frozen experiments, simulation, capability
mask, call/step/run/iteration/time budgets and bounded observable-action audit.
Completed experiments cannot be rerun or mutated. Cancellation stops scheduling,
rolls back an active candidate transaction and keeps the draft frozen for inspection. A session reviews one candidate and its outcome (APPLIED, REJECTED, CANCELLED or ended)
is final: one table in `src/agent/session_state.c` is the only writer of the session state, for the API, the provider runtime, the timer and the window alike
([AGENT_SESSIONS.md](AGENT_SESSIONS.md)).
Provider completion defaults to AWAITING_REVIEW; the model cannot apply, save or
undo. Explicit external clients can commit their candidate. All apply actions
remain undoable and revision-checked.

The Assistant chapter (Phase UI-3, [UI3_REPORT.md](UI3_REPORT.md); it replaced the AGENT panel) uses this same host. It shows the tasks (24C) and the activity of the agents in plain words:
who (declared, not verified), what they are doing, what they changed, the evidence, the candidate with Apply and Reject; the provider configuration, goal and budget are in the
Assistant settings (advanced) with what leaves the machine. Other chapters remain independent of providers.
Session data is local process state by default. Explicit audit export is a client
operation; no conversation or credential is silently added to engineering files.


Phase 6 moves monotonic time and provider process/socket details behind
`lab/platform.h`. The provider loop still owns requests and the authoritative
thread still executes tools. No schema/provider semantics change. Bundle resource
discovery replaces a cwd-relative cloud helper; LAB_PYTHON selects Python through
an executable reference. State paths are centralized with a development override.
The API v2 golden corpus remains unchanged; macOS native behavior is pending.

Providers receive a compact projection of canonical discovery (name, description,
input schema, read-only status). Output schemas and error catalogs remain available
through discovery without repeating them in every model prompt. All permission
enforcement stays in the host, independently of provider instructions.
