# External coding agent quick start

Codex, Claude Code or any command-capable local client can use this interface.
No embedded model, API key, account, MCP server or extra coding-agent install is
needed. Ergaster owns the live definition; never edit its manifest behind it.
Clients without a shell (Claude Desktop, chat apps) can use the MCP bridge instead: see [MCP.md](MCP.md).

```sh
mkdir -p .local/agent
build/release/labctl serve --load build/two-wheel-rover.lab --socket .local/agent/lab.sock
# In another terminal:
build/release/labctl api-info .local/agent/lab.sock --json
build/release/labctl tools .local/agent/lab.sock --json
build/release/labctl describe-tool .local/agent/lab.sock controller.set --json
build/release/labctl session .local/agent/lab.sock 'Tune wheel speed within current limit' --json
```

Use the returned session token (shown below as TOKEN). All calls print only JSON.
A GUI host listens at `.local/agent/laboratory.sock` by default; override with
`LAB_AGENT_SOCKET`. Its authoritative main thread processes the same requests.
Do not start another host on an already-owned project.

```sh
build/release/labctl call .local/agent/lab.sock TOKEN project.inspect '{}'
build/release/labctl call .local/agent/lab.sock TOKEN draft.create '{}'
build/release/labctl call .local/agent/lab.sock TOKEN controller.list '{"limit":8}'
build/release/labctl call .local/agent/lab.sock TOKEN model_cards.list '{}'
build/release/labctl call .local/agent/lab.sock TOKEN experiment.create '{"stride":10}'
build/release/labctl call .local/agent/lab.sock TOKEN experiment.run '{"id":"1","steps":1000}'
build/release/labctl call .local/agent/lab.sock TOKEN experiment.status '{"id":"1"}'
build/release/labctl call .local/agent/lab.sock TOKEN experiment.channels '{"id":"1","prefix":"motor","limit":8}'
```

Discover actual channel names/source IDs; do not assume labels or IDs. Wait until
complete before measuring. Record peak current and final wheel velocity. Edit a
candidate through `controller.set`, `device.set` or `parameter.set` with discovered
IDs, create a second experiment and compare the same channels. Inspect warnings
and model assumptions before making an engineering claim.

```sh
build/release/labctl call .local/agent/lab.sock TOKEN draft.diff '{}'
build/release/labctl call .local/agent/lab.sock TOKEN transaction.validate '{}'
build/release/labctl call .local/agent/lab.sock TOKEN draft.commit '{}'
# Or draft.discard to reject. Commit checks the draft base automatically.
python3 tools/agent_audit.py .local/agent/lab.sock TOKEN .local/agent/exported-session
```

An optional final decimal-string argument to `labctl call` supplies
`expected_revision`. A conflict requires reinspection/new candidate; never guess
that a stale proposal still applies. For explicit begin/call/commit transactions,
keep one socket connection open or use stdio; disconnect rolls back an open
transaction. Independent draft edits survive normal one-call CLI connections.

`labctl request SOCKET 'JSON'` exposes the full protocol, including custom session
budgets and permission masks. `--read-only` on serve caps sessions to inspection.
Save permission is separate and must be requested when creating a session; the
save tool has no model-controlled filesystem path.

A session reviews one candidate: after `draft.commit` or `draft.discard` it is finished, `session.cancel` on it is refused with `INVALID_SESSION_STATE` (the recorded
outcome never changes, [AGENT_SESSIONS.md](AGENT_SESSIONS.md)), and the next candidate gets a new session.

Exported audit packages contain observable actions/results, never hidden model
reasoning. Session limits are explicit: restart only after exporting work you
want to keep. Runtime state and conversations are not engineering document data.
Claude Code readiness means protocol/documentation compatibility; live Claude
Code execution is not certified or required.


## Apple Silicon workflow

Phase 6B validated the public interface against a real Cocoa/Metal application,
including a live Codex draft/experiment/compare/commit/discard workflow. See the
[native report](PHASE6B_MACOS_NATIVE_VALIDATION_REPORT.md). After a native Mac build:

```sh
open build/Ergaster.app --args "$HOME/Projects/Arm.lab"
LABCTL="$PWD/build/Ergaster.app/Contents/MacOS/labctl"
LAB_SOCKET="$HOME/Library/Application Support/org.laboratory.development/agent/laboratory.sock"
"$LABCTL" system-info
"$LABCTL" api-info "$LAB_SOCKET" --json
"$LABCTL" tools "$LAB_SOCKET" --json
"$LABCTL" session "$LAB_SOCKET" 'Inspect arm and propose a reviewed change' --json
# Use the returned session token with the same draft/tools.call workflow above.
```

LAB_STATE_DIR overrides local state; LAB_AGENT_SOCKET overrides the socket path
when launching the executable. Unix path length is checked against the host's
sockaddr_un capacity. Stdio is also unchanged: `labctl serve --load PATH --stdio`.
No MCP, cloud model or Linux path is required by an external Codex/Claude client.


## A complete scenario: redesign the Box 139.104 g through the API only

`tools/agent_scenario_box.py` inspects the demo project (`examples/nonlinear-arc-length-demo.lab`, always a copy), opens a draft, changes the wall thickness of the Box,
solves linear buckling and the arc-length path on the draft, reads stability, critical points, termination and the NumericalEvidence, compares the draft with the baseline,
decides by a stated rule between `draft.commit` and `draft.discard`, and undoes and redoes the commit. `--socket` attaches it to a running application (the window follows: the
review pane shows the draft and the diff, then Applied / Rejected, the revision and the unsaved flag); `--exe` runs it on a headless host. `tests/test_agent_scenario.py` is its non-UI test.
