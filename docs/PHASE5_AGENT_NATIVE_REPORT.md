# Phase 5 — Agent-native engineering system

Phase 5 adds the Engineering API and agent execution/review path to the accepted
Phase 4 baseline `88141142a38ce7b93a7992e5461830fd9853f2cf`. Project-owned core
remains C17. All work and validation artifacts stay under `/data/lab`.

## Engineering API

Engineering API **v1** has **126 discoverable tools** covering project/scene,
CAD, materials, mechanics, electronics, controllers, simulation, experiments,
analysis, model cards, warnings, sessions and drafts. One registry owns tool
names, descriptions, permissions, typed input schemas and result envelopes.
`tools.list` and `tools.describe` expose that registry to every provider/client.
IDs are exact decimal uint64 strings; physical numbers use explicit SI schema
conventions. No C pointer, struct layout or provider-specific call identifier is
part of the engineering protocol.

`src/agent/records.c` translates typed record/semantic requests into existing
Command Core commands. Persistent tools cannot mutate the model through a
second editing implementation. Simulation/runtime tools act on independent
instances and do not enter undo history. Inspection is paginated and supports
relevant type, prefix and owner filters. Device parameters, evaluated CAD
status, mass properties, model assumptions and runtime warnings are accessible.
The compatibility corpus freezes five protocol requests and all 126 schemas.

## Protocol and ownership

`labctl serve` hosts the same API over newline-framed JSON-RPC-style **stdio** or
**Unix sockets**. `labctl tools`, `describe-tool`, `session`, `call`, and `request`
are public machine-readable clients. Native Ergaster polls the same server on
the authoritative main thread; external commits immediately update the live
model. There is no worker thread writing project definitions.

Unix sockets are mode 0600. There is no TCP Engineering API, public listener,
MCP dependency or remote-control service. Canonical-path writer locks prevent
cooperating GUI/headless/CLI processes from simultaneously owning a project;
owner saves retain the lock. Parsing rejects duplicate keys, invalid Unicode,
non-finite numbers, truncated/oversized messages and excessive nesting.
Requests are below 64 KiB, responses bounded to 256 KiB, with eight clients,
eight sessions and one outstanding response per connection.

## Drafts, transactions and revisions

Every agent edit requires an independent draft and retained base definition.
Explicit transactions validate and commit or roll back; command failures and
client disconnects roll back an active transaction. Publishing validates the
base live revision and creates **one undoable Command Core history entry**.
Stale candidates return `PROJECT_REVISION_CONFLICT`; stable IDs and allocator
high-water marks survive undo/redo. Discard does not affect the live project.

Structured diffs identify record type/ID, action, and old/new fields, including
transforms and controller source. Pagination keeps inspection bounded. Embedded
models propose changes; Apply/Reject remains a user action. External clients can
explicitly commit. There is no auto-apply mode.

## Agent runtime

`src/agent/provider.c` owns the provider-independent tool loop. Sessions contain
goal/provider/model, permissions, draft, simulation, frozen experiments,
observable tool history, status and final response. Defaults and hard bounds
cover calls, iterations, runs, simulation steps, result values and elapsed time.
Cancellation kills a pending provider process group, stops scheduled simulation
between steps, rolls back an open transaction and leaves a valid reviewable
draft. It does not interrupt the middle of a numerical solver kernel.

Audit entries retain arguments and results or bounded summaries, revisions,
errors and experiment actions. Arguments above 4,095 encoded bytes are rejected
before mutation. Once the bounded audit is full, further non-control actions
stop rather than proceeding unlogged. Explicit `tools/agent_audit.py` exports
machine JSON and a human-readable summary. No hidden model reasoning is logged.
Default session history stays outside engineering documents.

`candidate.evaluate` compares a selected final-value objective and a sampled
peak constraint, with bounded candidate/run counts. It is a structured
experiment helper, not an optimization algorithm. Reusable rover, arm and CAD
mass goals are in `examples/agent-goals.json`.

## Providers

| Path | Implementation | Validation |
| --- | --- | --- |
| Local | Configured trusted executable, persistent stdin/stdout JSON, strict envelopes, bounded retries, timeout/cancel | Mock process contract PASS; live model SKIPPED |
| OpenAI | Optional Python standard-library adapter, current Responses API, canonical tool translation and continuation | Synthetic HTTP CONTRACT PASS; LIVE NOT TESTED |
| Anthropic | Optional Python standard-library adapter, Messages/tool-use/tool-result semantics | Synthetic HTTP CONTRACT PASS; LIVE NOT TESTED |
| External | Direct public Engineering API; no model inside Ergaster required | Separate-process and active Codex workflows PASS |

Official API references and checked contracts are in `AI_PROVIDERS.md`. No API
key was requested, no live cloud inference was called, and no model was loaded,
copied or downloaded. `/data/ai` was not accessed. Claude Code was not installed
or invoked: generic protocol readiness PASS, live Claude Code SKIPPED.

Provider configuration is explicit ignored local machine state. Secrets are
environment references, never project fields or command-line key arguments.
Known configured values are redacted from response/audit/UI error text. Cloud
errors omit response bodies and headers; redirects are refused. Local provider
executables are trusted configuration, not an OS sandbox for arbitrary code.
The model itself has no shell or unrestricted filesystem/network tool.

## Native UI

AGENT is additive to BUILD/WIRE/CODE/SIMULATE/ANALYZE. It exposes LOCAL, OPENAI,
ANTHROPIC and EXTERNAL modes, model/endpoint or executable, goal, permissions,
budget, Run/Cancel, status, sessions, tool timeline, warnings and final response.
Structured draft preview shows changed fields and old/new values; Apply and
Reject use the same API. Completed agent runs can open in ANALYZE through shared
immutable result ownership. External socket edits and session progress appear
without reload. Ergaster remains fully usable with no provider configured.

Native acceptance includes a separate public socket client committing while the
actual application is running, then verifies the visible model/session state.
It also checks GPU output. No screenshot/review package was created.

## Acceptance and active Codex evidence

The deterministic mock agent inspects a coupled rover, edits a draft controller,
runs two experiments, reads/compares channels, proposes a result, and exercises
commit/undo/redo. A separate process uses only public discovery and tool calls.
Both pass. API-driven and equivalent direct simulation energy samples match
exactly in a dedicated regression test.

The active Codex session independently used public `labctl` commands against a
headless host on `.local/agent/codex-rover.lab`. It discovered schemas, inspected
controllers/devices/model cards, created a draft, ran candidate A, changed the
PI wheel-speed target from 6 to 4 rad/s, ran B, measured/compared, validated,
committed and verified revision 2 -> 3. It then closed the session/host. No
private test hook or direct engineering-file edit was used in this workflow.

Each run covered 0.5 s, 1,000 mechanics steps, 101 recorded samples and 170
channels. Both runs reported zero runtime warning bits.

| Measured quantity | A: target 6 rad/s | B: target 4 rad/s |
| --- | ---: | ---: |
| Left motor sampled peak current | 3.791993111 A | 2.622261224 A |
| Right motor sampled peak current | 3.798576502 A | 2.522393457 A |
| Left joint final angular velocity | 3.309805937 rad/s | 1.624869249 rad/s |
| Chassis final X position | -0.053987046 m | -0.017310358 m |

B meets the chosen **sampled** 3.5 A peak-current threshold and retains wheel
motion, with reduced travel. This short transient does not establish settled
speed regulation or bound unrecorded PWM-substep peaks. It proves the
inspect/edit/experiment/compare/review loop, not an optimal rover design or
universal certification of Codex products.

Observable public-interface audit exports remain in ignored local directories:
`.local/agent/codex-public-audit/` and `.local/agent/codex-final-audit/`.
Completed experiment A remains immutable and associated with its original
revision after candidate B is applied.

## Performance

Release measurements on the development host are a baseline, not portability
or real-time guarantees. C API measurements use the actual two-wheel rover;
stdio transport measures blank-project summaries and includes Python JSON and
pipe overhead.

| Operation | Measured cost |
| --- | ---: |
| 100 entity inspections | 0.839 ms total; 8.387 us/call |
| Rover project summary | 10.928 us |
| Draft mutation | 14.552 us |
| Rover draft clone | 51.440 us |
| Experiment setup, excluding stepping | 237.856 us |
| JSON parse/encode round trip | 2.615 us |
| 100 sequential public stdio calls | 3.741 ms total; median 37.704 us, max 90.032 us |

Reproduce with `make benchmark-agent` and
`python3 tests/bench_agent_protocol.py`. Log: `build/phase5-benchmark.log`.
No solver optimization or numerical-method change was needed for API overhead.

## Validation and regression

- Release and debug builds: PASS with C17, strong warnings and `-Werror`.
- Full **26 C test executables**: PASS in release, debug and combined ASan/UBSan.
  This includes all 23 prior-phase executables plus three agent executables.
- Three Python suites: public protocol/ownership, provider HTTP contracts, and
  frozen compatibility corpus: PASS. Protocol/compatibility also run against
  the sanitized executable.
- Agent fault suite: **157 allocation failures** and **2,000 mutated protocol
  inputs**, with project invariants and secret-redaction checks: PASS.
- Runtime tests cover strict malformed replies/retries, provider errors,
  timeout/cancel, review barriers, bounded audit admission, permissions,
  revision conflicts, atomic undo/redo and exact numerical equivalence.
- Native acceptance: Foundation **32**, CAD **47**, mechanics **58**, electrical
  **110**, AGENT **15** checks: PASS. Latest native AGENT path also runs under
  combined ASan/UBSan, including the external client.
- Final agent-only hardening was rechecked in release/debug/sanitizer builds
  after the full numerical suites; no sanitizer suppressions were introduced.

Evidence logs are ignored under `build/phase5-*.log`, including full release,
debug and sanitizer runs, final agent tests, provider contracts, protocol checks
and native workspaces. ASan PASS; UBSan PASS. Accepted Phase 1–4 model behavior,
persistence/migrations, controllers and multiphysics remain passing.

## Persistence, dependencies and limits

Document format remains **v4** and v1–v4 loading is preserved. API v1, existing
operation/solver/model versions and local provider-config version are separate.
Agent conversations and credentials are not added to project persistence.
Completed results can be explicitly stored through the existing result boundary.

No new third-party C source, package, framework, model or runtime solver was
added. Cloud adapters use optional existing Python standard library (validated
with Python 3.12.3); native/core builds do not require a configured cloud/local
model. Existing Sokol/platform dependencies are unchanged.

Actual v1 limits: POSIX stdio/Unix process adapter; no TCP, MCP, streaming or
macOS implementation; eight concurrent sessions; bounded in-memory audit and
conversation with explicit export rather than automatic session restoration;
one million scalar result values per admitted run; cancellation between solver
steps; compact shared output envelopes rather than exhaustive per-result data
schemas; long GUI diff values have a bounded preview, with full detail through
API/export. Capabilities and warnings do not certify a model's engineering
judgment. Provider live behavior remains untested as stated above.

## Git and preservation

Four coherent task commits on `main`:

1. `0d6bf2d` — versioned API, transactional drafts and local protocol.
2. `24bd4e2` — bounded provider runtime and native review workspace.
3. `6882e4d` — ownership, audits, compatibility and cross-domain acceptance.
4. Final validation/report commit containing this file and the benchmark/final
   audit tests. Its exact hash is obtained with
   `git log -1 --format=%H -- docs/PHASE5_AGENT_NATIVE_REPORT.md`; a commit cannot
   embed its own content hash. The final terminal summary records that hash.

Final tracked working tree: clean after the report commit; ignored builds,
logs, runtime projects and explicit audits remain local. No remote push, branch,
secondary repository, model download, `/data/ai` modification or
`/data/monitoring` modification occurred.

## Next sector

Recommend the planned macOS/Apple Silicon port: isolate the existing POSIX
process/ownership transport details and validate the unchanged API corpus and
native workspaces on that platform. No port or new scientific domain was begun.
