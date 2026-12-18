# Optional model providers

Ergaster builds and runs offline with no model configured. Agent Runtime is C17;
models cannot call a shell or modify internal model records. A trusted configured
provider executable receives structured context over stdin and returns strict
JSON over stdout. It is an adapter process, **not an OS sandbox for an untrusted
executable**. Only choose executables you trust. No weights are stored or fetched.

The native Assistant settings (advanced; Phase UI-3 moved them there from the AGENT panel) select LOCAL, OPENAI, ANTHROPIC or EXTERNAL, and say for each what leaves the machine. LOCAL
requires an executable path (no shell expansion or arguments). The executable
implements the line protocol below; a wrapper can connect an existing model
runtime without changing it. Cloud modes use the optional `python3
tools/agent_provider.py` standard-library helper. Python is not needed by the
Engineering API, external clients, core solvers, or model-free application.

Cloud adapters require an explicitly configured model, with no obsolete default.
OpenAI reads `OPENAI_API_KEY`; Anthropic reads `ANTHROPIC_API_KEY`. C callers may
configure another environment-variable reference. No key enters a project or a
command-line argument. Missing credentials produce CREDENTIALS_NOT_CONFIGURED.
Endpoints default to official HTTPS APIs; optional overrides allow HTTPS or
loopback HTTP for contract testing. Redirects are rejected. No startup request.

Contracts checked against official documentation on 2026-10-12:

- [OpenAI Responses function calling](https://developers.openai.com/api/docs/guides/function-calling): function tools, function_call items, function_call_output continuation; reasoning items are retained. `store:false`, explicit model, bounded output; no Assistants API.
- [Anthropic Messages](https://platform.claude.com/docs/en/api/messages/create) and [tool results](https://platform.claude.com/docs/en/agents-and-tools/tool-use/handle-tool-calls): separate system parameter, input_schema, assistant tool_use and user tool_result blocks, version header 2023-06-01.

Canonical dotted tool names map to `__` names only inside cloud adapters. Native
schemas come from the C registry; there are no separately maintained tool lists
in the adapters. Provider-specific call IDs/blocks never enter Engineering API.
No streaming is implemented. Contracts are tested with a synthetic local HTTP
server; **OpenAI LIVE NOT TESTED, Anthropic LIVE NOT TESTED**. No keys requested.

## Local process protocol v1

One JSON object per line. Initial request contains `version:1`, instructions,
goal, model, compact project summary and tools from the registry. Subsequent
requests contain `version:1,results:[{id,name,result}]`. The process maintains its
own bounded model context. The supplied cloud helper bounds it to 256 KiB.

Responses are exactly one of:

```json
{"type":"tool_calls","calls":[{"id":"1","name":"device.list","arguments":{"limit":8}}]}
{"type":"final","text":"Measured outcome and limitations."}
{"type":"provider_error","code":"MODEL_UNAVAILABLE"}
```

At most eight calls per turn, unique IDs, object arguments; output limit 65,535
bytes and final text below 2,048 bytes. Malformed envelopes receive at most two
correction attempts before stopping. No partial batch is executed for an invalid
envelope. Individual tools retain transactional validation. Unknown fields or
unsupported tools fail through the API. A pending experiment is allowed to
complete before the next model request, so polling does not consume every turn.

Timeout/cancel kills the adapter process group and closes pipes. No provider
worker mutates the project. The authoritative C loop executes normalized calls,
with per-session budgets and permissions. Providers cannot publish, save or undo
live changes; human review remains necessary. EXTERNAL uses no embedded provider
and may explicitly commit its candidate through the public API.

No live local model was required for development; process-contract fixtures test
valid multistep loops, malformed output, error, timeout and cancellation.

The SAVE CONFIG action writes ignored `.local/agent/provider.json` atomically,
mode 0600. Its version-1 fields are `mode` (LOCAL=0, OPENAI=1, ANTHROPIC=2,
EXTERNAL=3), `executable`, `model`, `endpoint`, `key_environment`. Unknown fields,
including credential-value fields, are rejected on load. Only explicitly saving
configuration writes this file; sessions otherwise remain local runtime state.
