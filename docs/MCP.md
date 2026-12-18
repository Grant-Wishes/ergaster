# MCP bridge

`tools/lab_mcp.py` serves Ergaster to Model Context Protocol clients: Claude Desktop, Claude Code, Codex, Cursor,
or anything else that speaks MCP over stdio. It is a translation layer, not a second API. Every tool, schema,
permission, budget, draft and review rule is the Engineering API v2's own ([AGENT_API.md](AGENT_API.md)). Agents that
can run commands do not need it: `labctl` stays the reference interface ([EXTERNAL_AGENTS.md](EXTERNAL_AGENTS.md)).

The bridge uses only Python's standard library and adds no network listener.

## Start

```sh
python3 tools/lab_mcp.py --project build/two-wheel-rover.lab        # starts its own labctl serve --stdio
python3 tools/lab_mcp.py --socket .local/agent/laboratory.sock      # drives the running application
```

| Option | Meaning |
|---|---|
| `--project DIR` / `--socket PATH` | own host on a project, or the Unix socket of a running host (one of the two) |
| `--labctl PATH` | executable to start (default `build/release/labctl`, then `build/cuda/labctl`, then `PATH`) |
| `--families a,b` | expose only these tool families, e.g. `structural,draft,project,session` |
| `--gateway` | expose 5 generic tools (find, describe, call, new session, session status) instead of 322 |
| `--read-only` | read-only host and only non-mutating tools |
| `--permissions N` | session bitmask, default 31 (READ, EDIT, SIMULATE, EXPERIMENT, RUNTIME; **not** SAVE) |
| `--goal TEXT`, `--max-calls`, `--max-steps`, `--max-experiments`, `--timeout` | goal and budgets of the sessions it opens |
| `--model NAME` | the identity its sessions declare (`session.create` `model`): the window writes it next to the agent's changes and in its proposal bar ("gpt-6.3-astra proposes 2 changes"). Default: the client's own name from the MCP `initialize` request (`clientInfo.name`, e.g. `codex-mcp-client`). Declared, never verified |

A socket path longer than the 103 bytes a Unix address allows on macOS (a project deep in a home directory) is reached from its directory (v0.1); the application itself must
bind a path that fits (`LAB_AGENT_SOCKET`, and it says so when it does not). Setting up Codex and Claude Code against the running application, step by step: [AGENTS_QUICKSTART.md](AGENTS_QUICKSTART.md).

The bridge reconnects before sending a new request if it detects an idle disconnect. It never replays an edit whose outcome is unknown.
In **Ask before applying**, inspect `draft_diff` and leave the draft for the person in the window.
External `draft_commit` and `project_save` return `PERMISSION_DENIED` immediately. No commit is queued.
The draft stays open for review. Do not retry the commit. Stored result changes, `task_accept`,
`task_reject`, `task_cancel` and `task_purge` are refused too.

Include `task` in any `--families` filter for delegated tasks. In Ask, `task_claim`, `task_attempt_record`,
`task_propose`, `task_finish` and `task_run` can update the journal. At `PROPOSAL_READY` leave the decision
to the person on the task card. Read the decision with `task_inspect` using the task ID. Use
`lab_session` to check the working draft. A working draft and a task proposal have separate reviews.

`draft_save_as_variant` edits a draft. In Ask, wait for the person to approve it before
referencing a new variant by ID. To propose an admissible attempt directly, use its index.

With `--socket` the tool descriptions explain what happens in Ask. This also applies to
`lab_find_tools` and `lab_describe_tool` in gateway mode. These notes describe the policy
even when the person has selected Apply automatically. They do not detect the current mode.
For an Ask refusal, read the recovery hint in the MCP error text and leave the decision to the person.

A private host exits on bridge shutdown. Its default permission mask
excludes SAVE, so `draft_commit` alone leaves no change on disk. See [the quickstart](AGENTS_QUICKSTART.md) for time and session limits.

All 322 schemas are about 120 kB. For a client that loads every tool definition into the model's context, or that
caps the number of tools, use `--families` or `--gateway`.

## Client configuration

Claude Code:

```sh
claude mcp add ergaster -- python3 /path/to/lab/tools/lab_mcp.py --project /path/to/project.lab
```

Claude Desktop (`claude_desktop_config.json`) and other clients with the same `mcpServers` format:

```json
{"mcpServers": {"ergaster": {"command": "python3",
  "args": ["/path/to/lab/tools/lab_mcp.py", "--project", "/path/to/project.lab"]}}}
```

Codex (`~/.codex/config.toml`):

```toml
[mcp_servers.ergaster]
command = "python3"
args = ["/path/to/lab/tools/lab_mcp.py", "--project", "/path/to/project.lab"]
```

## What the bridge does

- **Names:** `.` becomes `_` (`draft.create` is `draft_create`), because several clients accept only
  `[A-Za-z0-9_-]` in tool names. The original name is the tool's `title` and appears in its description.
- **Sessions:** the first call opens an Ergaster session with the configured goal, permissions and budgets. A session
  reviews one candidate. After a successful `draft_commit`, `draft_discard` or `session_cancel`, the next call opens a new session.
  `lab_new_session` starts one with another goal or fewer permissions; it can never exceed `--permissions`.
  `lab_session` shows the status and budgets.
- **Revisions:** `expected_revision`, a top-level parameter of `tools.call`, is an optional argument of every mutating
  tool; the bridge moves it out of `arguments`.
- **The draft (v0.1):** an edit refused only because the session has no draft yet (`persistent agent edits require draft.create`) makes the
  bridge open the draft and repeat the edit: both live agents' first edit had met that refusal. Nothing else opens a draft (a `project.undo`
  never does).
- **The window (v0.1)**. In the two-pane view **Accept** and **Apply automatically** publish pending edits and
  keep the external session open. When the bridge detects that the draft base moved it adds `bridge_note` to
  the result in both the JSON text and `structuredContent`. A clean draft can also follow the person's edits.
  Check `lab_session` and `draft_diff` for the current base and pending edits. Saving is separate.
  In the Assistant chapter **Apply** ends the session as `APPLIED`. **Reject** ends it as `REJECTED` and discards
  only pending edits. Earlier approvals stand. You can read the outcome with `lab_session` or `session_inspect`
  and review `session_audit`. Before any other ordinary API call, the bridge checks whether the window ended
  the session. If so, that call fails once with `INVALID_SESSION_STATE` without doing the work. The next call
  opens a new session on the live project. See [agent sessions](AGENT_SESSIONS.md).
- **Budgets (v0.1):** a refusal for an exhausted budget carries a note that a convergence study counts one experiment per level and that the
  person can start the bridge with `--max-experiments N` (the window's host allows up to 32 per session; the default stays 8).
- **Errors:** an Ergaster error (`PERMISSION_DENIED`, `PROJECT_REVISION_CONFLICT`, `BUDGET_EXHAUSTED`, model errors)
  is a tool result with `isError: true`, its structured code, the record ID and the recovery hint. Only protocol
  faults (unknown method or tool) are JSON-RPC errors.
- **Results:** the tool result is the API result as JSON text, plus `structuredContent` for clients on protocol
  2025-06-18 or later. Annotations carry `readOnlyHint` and `destructiveHint` from the registry.
- **Protocol:** 2024-11-05 to 2025-11-25, stdio transport, one JSON object per line, batches accepted.

Budget exhaustion is not worked around: when a session runs out, the call fails and only an explicit
`lab_new_session` gives a new budget.

## Validation

`tests/test_mcp_bridge.py` (a `tools/validate.py` workflow, so part of `make verify`) drives the bridge as a client.
It checks the handshake and the registry, a discarded and a committed draft against the live revision, a structured
error, a structural solve of the bracket example, the gateway, family filtering and the read-only host. The
bridge was also checked with the official MCP Python SDK client (`mcp` 2.3.0, protocol 2025-11-25).
